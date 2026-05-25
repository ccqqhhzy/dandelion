// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <sys/time.h>
#include <sys/timerfd.h>
#include <sys/epoll.h>
#include <unistd.h>
#include "minheap_timer.h"


using namespace dandelion;
using namespace std::chrono;

MinHeapTimer::MinHeapTimer(size_t pool_capacity) 
    : task_pool_(std::make_shared<ResourcePool<TimerTask>>(pool_capacity)), 
      min_heap_(greater_),
      epollfd_(-1),
      timerfd_(-1) {
}

MinHeapTimer::~MinHeapTimer() {
    stop();
    
    if (thread_.joinable()) {
        thread_.join();
    }

    if (epollfd_ > 0) {
        close(epollfd_);
        epollfd_ = -1;
    }

    if (timerfd_ > 0) {
        close(timerfd_);
        timerfd_ = -1;
    }
}

void MinHeapTimer::stop() {
    Stoppable::stop();

    if (timerfd_ > 0) {
        uint64_t expire = 0;
        int ret = ::write(timerfd_, &expire, sizeof(expire));
        (void)ret;
    }
}

void MinHeapTimer::start() {
    thread_ = std::thread( [&]() { this->run(); } );
}

void MinHeapTimer::run() {
    if (!addTimerFd()) {
        return;
    }

    auto scale = std::make_shared<TimerTask>();
    std::vector<std::shared_ptr<TimerTask>> vec_expire_task;
    vec_expire_task.reserve(10240);

    while (!stopRequested()) {
        tick();
        handleExpiredTasks(scale, vec_expire_task);
        task_pool_->doRecycle();
    }
}

bool MinHeapTimer::addTimerFd() {
    timerfd_ = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (timerfd_ == -1) {
        return false;
    }

    struct itimerspec spec = {
        .it_interval = { .tv_sec = 0, .tv_nsec = 1000000},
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

bool MinHeapTimer::tick() {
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

void MinHeapTimer::handleExpiredTasks(const std::shared_ptr<TimerTask>& scale,
                    std::vector<std::shared_ptr<TimerTask>>& vec_expire_task) {
    // 获取期满的定时任务
    uint64_t expiration = getNowSteadyTimestampMs();
    scale->setExpiration(expiration);
    min_heap_.pop(scale, vec_expire_task);

    for (auto& task : vec_expire_task) {
        if (task->isCancel()) {
            continue;
        }

        if (task->isRepeat()) {
            task->updateExpiration();
            min_heap_.push(task);
        }
        
        task->callback_();
    }
}

uint64_t MinHeapTimer::getNowSteadyTimestampMs() {
    return duration_cast<milliseconds>(
        steady_clock::now().time_since_epoch()
    ).count();
}

std::shared_ptr<TimerTask> MinHeapTimer::schedule(uint64_t delay_ms, 
                                                  TimerCallback cb, 
                                                  bool is_repeat) {
    std::shared_ptr<TimerTask> task = task_pool_->get();
    if (!task) {
        return nullptr;
    }

    task->init(delay_ms, cb, is_repeat);
    min_heap_.push(task);
    return task;
}

void MinHeapTimer::cancel(const std::shared_ptr<TimerTask>& task) {
    if (task) {
        task->setCancel();
    }
}