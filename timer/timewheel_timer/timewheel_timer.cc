// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <chrono>
#include <unistd.h>
#include <sys/time.h>
#include <sys/timerfd.h>
#include <sys/epoll.h>

#include "timewheel_timer.h"
#include "rdtsc.h"
#include "common/util.h"


using namespace dandelion;
using namespace std::chrono;

TimeWheelTimer::TimeWheelTimer(size_t pool_capacity,
                               size_t level1_size, 
                               size_t level2_size, 
                               size_t level3_size,
                               uint32_t tick_ms) 
    : task_pool_(std::make_shared<ResourcePool<Task>>(pool_capacity, 256)),
      level1_(level1_size),
      level2_(level2_size),
      level3_(level3_size),
      level1_size_(level1_size),
      level2_size_(level2_size),
      level3_size_(level3_size),
      tick_(tick_ms),
      pending_tasks_(pool_capacity),
      epollfd_(-1),
      timerfd_(-1) {
    assert(tick_ >= 15);
    cpu_freq_ = get_cpu_frequency();
}

TimeWheelTimer::~TimeWheelTimer() {
    stop();

    if (thread_.joinable()) {
        thread_.join();
    }

    clearAllTasks();

    if (epollfd_ > 0) {
        close(epollfd_);
        epollfd_ = -1;
    }

    if (timerfd_ > 0) {
        close(timerfd_);
        timerfd_ = -1;
    }
}

void TimeWheelTimer::stop() {
    Stoppable::stop();

    // wakeup epoll_wait()
    if (timerfd_ > 0) {
        uint64_t expire = 0;
        int ret = ::write(timerfd_, &expire, sizeof(expire));
        (void)ret;
    }
}

void TimeWheelTimer::clearAllTasks() {
    for (auto& bucket : level1_) {
        bucket.clear();
    }

    for (auto& bucket : level2_) {
        bucket.clear();
    }

    for (auto& bucket : level3_) {
        bucket.clear();
    }
}

std::shared_ptr<TimeWheelTimer::Task> TimeWheelTimer::schedule(
        uint64_t delay_ms,
        std::function<void()> cb, 
        bool is_repeat) {
    auto task = task_pool_->get();
    if (!task) {
        return nullptr;
    }

    task->id = generateTaskId();
    uint64_t now = rdtsc_to_ms(rdtsc(), cpu_freq_);
    task->expire_time = now + delay_ms;
    task->callback = std::move(cb);
    task->is_repeat = is_repeat;
    task->interval = delay_ms;
    task->cancel.store(false);

    // enqueue func: Allocates memory if required
    if (pending_tasks_.enqueue(task)) {
        return task;
    }

    return nullptr;
}

uint64_t TimeWheelTimer::generateTaskId() {
    return ++task_id_;
}

void TimeWheelTimer::start() {
    thread_ = std::thread( [&]() { this->run(); } );
}

void TimeWheelTimer::run() {
    if (!addTimerFd()) {
        return;
    }

    Util::forceFpuInit();

    uint64_t now = rdtsc_to_ms(rdtsc(), cpu_freq_);
    current_time_.store(now, std::memory_order_release);

    while (!stopRequested()) {
        tick();
        advanceTimeWheel();
        task_pool_->doRecycle();
    }
}

bool TimeWheelTimer::addTimerFd() {
    timerfd_ = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (timerfd_ == -1) {
        return false;
    }

    struct itimerspec spec = {
        .it_interval = { .tv_sec = 0, .tv_nsec = tick_ * 1000000},
        .it_value = { .tv_sec = 0, .tv_nsec = 1000000} // initial expiration
    };
    
    int ret = timerfd_settime(timerfd_, 0, &spec, nullptr);
    if (ret < 0) {
        return false;
    }

    epollfd_ = epoll_create1(0);
    struct epoll_event ev = {0};
    ev.events = EPOLLIN | EPOLLET;
    ev.data.fd = timerfd_;
    ret = epoll_ctl(epollfd_, EPOLL_CTL_ADD, timerfd_, &ev);
    if (ret < 0) {
        return false;
    }

    return true;
}

bool TimeWheelTimer::tick() {
    const int MAXEVENTS = 1;
    struct epoll_event events[MAXEVENTS] = {0};

    int n = epoll_wait(epollfd_, events, MAXEVENTS, -1);
    for (int i = 0; i < n; ++i) {
        if (events[i].data.fd == timerfd_) {
            uint64_t exp = 0;
            ssize_t s = ::read(timerfd_, &exp, sizeof(exp));
            if (s != sizeof(exp)) {
                break;
            }
            return true;
        }
    }
    return false;
}

void TimeWheelTimer::advanceTimeWheel() {
    uint64_t now = rdtsc_to_ms(rdtsc(), cpu_freq_);
    current_time_.store(now, std::memory_order_release);

    ++level1_index_;
    if (level1_index_ >= level1_size_) {
        level1_index_ = 0;
        ++level2_index_;
        if (level2_index_ >= level2_size_) {
            level2_index_ = 0;
            ++level3_index_;
            if (level3_index_ >= level3_size_) {
                level3_index_ = 0;
            }
        }
    }

    handleExpiredTasks();
}

void TimeWheelTimer::handleExpiredTasks() {
    addTaskFromPendingQueue();

    processBucket(level1_[level1_index_], true);

    if (level1_index_ == 0) {
        processBucket(level2_[level2_index_]);
    }

    if (level2_index_ == 0) {
        processBucket(level3_[level3_index_]);
    }

    addTaskFromMigrateQueue();
}

void TimeWheelTimer::addTaskFromPendingQueue() {
    uint64_t now = current_time_.load(std::memory_order_acquire);
    std::shared_ptr<Task> task;
    while (pending_tasks_.try_dequeue(task)) {
        if (!task) {
            continue;
        }
        
        uint64_t delay_ms = (task->expire_time > now) ? 
            task->expire_time - now : 0;
        addTask(task, delay_ms);
    }
}

void TimeWheelTimer::addTaskFromMigrateQueue() {
    uint64_t now = current_time_.load(std::memory_order_acquire);
    while (!migrate_tasks_.empty()) {
        auto task = migrate_tasks_.front();
        migrate_tasks_.pop();
        uint64_t delay_ms = (task->expire_time > now) ? 
            task->expire_time - now : 0;
        addTask(task, delay_ms);
    }
}

void TimeWheelTimer::addTask(const std::shared_ptr<TimeWheelTimer::Task>& task,
                             uint64_t delay_ms) {
    if (delay_ms < tick_ * level1_size_) {
        uint64_t level1_delay = delay_ms / tick_;
        size_t idx = (level1_index_ + level1_delay) % level1_size_;
        level1_[idx].push_back(task);
    } else if (delay_ms < tick_ * level1_size_ * level2_size_) {
        uint64_t level2_delay = delay_ms / (tick_ * level1_size_);
        size_t idx = (level2_index_ + level2_delay) % level2_size_;
        level2_[idx].push_back(task);
    } else {
        uint64_t level3_delay = delay_ms / (tick_ * level1_size_ * level2_size_);
        size_t idx = (level3_index_ + level3_delay) % level3_size_;
        level3_[idx].push_back(task);
    }
}

void TimeWheelTimer::processBucket(Bucket& bucket, bool is_level1) {
    uint64_t now = current_time_.load(std::memory_order_acquire);
    for (auto& task : bucket) {
        if (task->cancel.load()) {
            continue;
        }

        // level1 task(the lowest level) not need to migrate，
        // other level need to check expire_time to migrete
        if (is_level1 || now >= task->expire_time) {
            task->callback();
            if (task->is_repeat) {
                // as migrate task
                uint64_t new_expire_time = task->expire_time + task->interval;
                // 严重延迟，补偿时间
                if (new_expire_time <= now) {
                    new_expire_time = now + task->interval 
                        - (now % task->interval);
                }
                task->expire_time = new_expire_time;
                migrate_tasks_.push(task);
            }
        } else {
            migrate_tasks_.push(task);
        }
    }

    bucket.clear();
}

void TimeWheelTimer::cancel(const std::shared_ptr<TimeWheelTimer::Task>& task) {
    if (task) {
        task->cancel.store(true);
    }
}
