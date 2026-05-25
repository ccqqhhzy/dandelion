// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <string.h>
#include <assert.h>
#include <chrono>
#include <algorithm>

#include "scheduler.h"
#include "core/connection.h"
#include "common/util.h"


using namespace dandelion;

extern "C" {
    extern void swap(StackEnv* from, StackEnv* to) asm("my_swap");
};

thread_local std::shared_ptr<Scheduler> Scheduler::localScheduler_{nullptr};

Scheduler::Scheduler(uint32_t ready_queue_capacity) 
    : coroutine_pool_(std::make_shared<ResourcePool<Coroutine>>(
        kDefaultCoroutinePoolSize)),
      main_co_(nullptr),
      current_co_(nullptr),
      ready_queue_(ready_queue_capacity),
      suspend_timeout_ms_(kDefaultSuspendTimeoutMS) {
    Util::forceFpuInit();
    
    // Create main coroutine
    CoroutinePtr co = coroutine_pool_->get();
    if (!co) {
        return;
    }

    co->reset();
    co->setName("main");
    co->setStatus(CoStatus::Running);
    co->setIsMain(true);
    main_co_ = co;
    current_co_ = co;
}

Scheduler::~Scheduler() {
    clean();
}

CoroutinePtr Scheduler::createCoroutine(const std::string& name, CoFunc func) {
    CoroutinePtr co = coroutine_pool_->get();
    if (!co) {
        return nullptr;
    }

    co->reset();
    co->setName(name);
    co->setFunc(func);
    co->setIsMain(false);
    co->setScheduler(Scheduler::getLocalScheduler());
    co->setStatus(CoStatus::Ready);

    return co;
}

CoroutinePtr Scheduler::start(const std::string& name, CoFunc func) {
    CoroutinePtr co = createCoroutine(name, func);
    if (!co) {
        return nullptr;
    }

    co->setWeakSelf(co);

#if defined(__x86_64__)
    uint64_t sp = (((uint64_t)co->stack_ + co->stack_size_) & -16L)
        - sizeof(void*);
    co->context_.rsp = sp;
    co->context_.rip = (uint64_t)&Scheduler::routine;
    co->context_.rdi = (uint64_t)&co->weak_self_;
#elif defined(__i386__)
    char* sp = (char*)(co->stack_ + co->stack_size_ - 2*sizeof(uint64_t));
    sp = (char*)((uint64_t)sp & -16L);
    sp = sp - 12;
    co->context_.esp = (uint32_t)sp;

    uint32_t* parameter = (uint32_t*)(sp + 8);
    *parameter = (uint32_t)&co->weak_self_;
    // return address(%eip)放在 [%esp] 相当于 movl func, (%esp)
    uint32_t* ret_addr = (uint32_t*)(sp);
    *ret_addr = (uint32_t)&Scheduler::routine;
#endif

    CoroutinePtr pre_running_co = current_co_;
    if (!pre_running_co->is_main_) {
        pre_running_co->recordRealtimeStackUsage();
        ready_queue_.enqueue(pre_running_co);
    }

    co->status_ = CoStatus::Running;
    current_co_ = co;

    co->checkStackUsage();
    swap(&pre_running_co->context_, &co->context_);

    return co;
}

void Scheduler::routine(void* arg) {
    assert(arg);
    
    auto co_holder = static_cast<std::weak_ptr<Coroutine>*>(arg);
    CoroutinePtr co = co_holder->lock();
    assert(co);

    if (co->func_) {
        co->status_ = CoStatus::Running;
        co->func_();
    }

    co->status_ = CoStatus::Finished;

    co->scheduler_->broadcast(&co->cond_);

    co->scheduler_->yield();
}

void Scheduler::resume(CoroutinePtr co) {
    switch (co->status_) {
        case CoStatus::Suspended:      
            co->status_ = CoStatus::Ready;
            suspend_set_.erase(co);
            doResume(co);
            break;
        case CoStatus::Waiting:
            // WAITING 状态不能直接转为 READY
            // 可能正在等待多个协程
            // 必须通过被等待的对象调用 signal/broadcast
            break;
        case CoStatus::Ready:
            // 已经在ready队列，此处不要调用doResume，
            // runReadyCoroutines会调用
            break;
        default:
            return;
    }
}

void Scheduler::doResume(CoroutinePtr co) {
    if (co->status_ != CoStatus::Ready) {
        return;
    }

    CoroutinePtr pre_running_co = current_co_;
    if (!pre_running_co->is_main_) {
        ready_queue_.enqueue(pre_running_co);
    }

    co->status_ = CoStatus::Running;
    current_co_ = co;

    co->checkStackUsage();
    swap(&pre_running_co->context_, &co->context_);
}

void Scheduler::yield() {
    doYield(current_co_, suspend_timeout_ms_, false);
}

void Scheduler::sleep(uint64_t ms) {
    // main coroutine can't sleep, so arg is_waiting is false
    doYield(current_co_, ms, false);
}

void Scheduler::doYield(CoroutinePtr co,
                        uint64_t suspend_timeout_ms,
                        bool is_waiting) {
    assert(co);

    // Main coroutine waiting for other coroutine is allow to yield
    if (co->is_main_ && co == current_co_ && !is_waiting) {
        return;
    }

    if (CoStatus::Running == co->status_) {
        co->status_ = CoStatus::Suspended;
        co->suspended_ready_time_ = getCurrentTimeMs() + suspend_timeout_ms;
        suspend_set_.insert(co);
    } else if (CoStatus::Finished == co->status_) {
        finished_queue_.push(co);
    } else if (CoStatus::Waiting == co->status_) {
        // Do nothing, co had been enqueued to waiter queue by wait()
    }

    co->recordRealtimeStackUsage();

    CoroutinePtr pre_running_co = co;
    CoroutinePtr pending_co = getPendingCoroutine();

    if (pending_co != nullptr && pending_co != pre_running_co) {
        pending_co->status_ = CoStatus::Running;
        current_co_ = pending_co;
        pending_co->checkStackUsage();
        swap(&pre_running_co->context_, &pending_co->context_);
    }
}

CoroutinePtr Scheduler::getPendingCoroutine() {
    CoroutinePtr co;
    if (ready_queue_.try_dequeue(co) && co) {
        return co;
    }

    return main_co_;  
}

void Scheduler::wait(CoroutinePtr co) {
    // Not allow self-wait, avoid deadlock
    if (current_co_ == co || !co) {
        return;
    }

    while (co->status_ != CoStatus::Finished) {
        if (!current_co_->is_main_) {
            waitCond(&co->cond_);
        } else {
            // Suspended queue and ready queue maybe empty.
            // When main coroutine is waiting for other coroutine,it needs 
            // call runReadyCoroutines() to run ready coroutine at the same time.
            runReadyCoroutines();

            // Ready queue and suspended queue maybe empty, 
            // so need to sleep for avoiding busy loop.
            if (ready_queue_.size_approx() == 0) {
                if (suspend_set_.empty()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                } else {
                    uint64_t now = getCurrentTimeMs();
                    auto it = suspend_set_.begin();
                    uint64_t next_timeout = (*it)->suspended_ready_time_;
                    if (next_timeout > now) {
                        // Avoid busy loop and sleep too much time.
                        uint64_t wait_ms = std::min(next_timeout - now, 5UL);
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(wait_ms));
                    }
                }
            }

            // Above runReadyCoroutines() may cause co to be finished,
            // so need to check co is null or not.
            if (!co) { 
                break;
            }
        }
    }
}

void Scheduler::waitCond(CoCondition* cond) {
    CoroutinePtr curr_running_co = current_co_;
    curr_running_co->status_ = CoStatus::Waiting;

    cond->waiter.push(curr_running_co);

    doYield(curr_running_co, 0, true);
}

void Scheduler::broadcast(CoCondition* cond) {
    while (!cond->waiter.empty()) {
        signal(cond);
    }
}

void Scheduler::signal(CoCondition* cond) {
    if (cond->waiter.empty()) {
        return;
    }

    CoroutinePtr co = cond->waiter.front();
    co->status_ = CoStatus::Ready;
    cond->waiter.pop();

    ready_queue_.enqueue(co);
}

void Scheduler::runReadyCoroutines() {
    checkSuspendTimeout();

    CoroutinePtr co;
    while (ready_queue_.try_dequeue(co)) {
        if (!co) {
            continue;
        }
        doResume(co);
    }

    cleanFinishedCoroutines();

    coroutine_pool_->doRecycle();
}

void Scheduler::checkSuspendTimeout() {
    uint64_t now = getCurrentTimeMs();

    auto it = suspend_set_.begin();
    while (it != suspend_set_.end() 
            && now >= (*it)->suspended_ready_time_) {
        (*it)->status_ = CoStatus::Ready;
        ready_queue_.enqueue(*it);
        it = suspend_set_.erase(it);
    }
}

uint64_t Scheduler::getCurrentTimeMs() {
    auto duration = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        duration).count();
}

void Scheduler::cleanFinishedCoroutines() {
    // Main coroutine is responsible for cleaning up finished coroutines.
    if (current_co_ != main_co_) {
        return;
    }

    while (!finished_queue_.empty()) {
        finished_queue_.pop();
    }
}

void Scheduler::clean() {
    CoroutinePtr co;
    while (ready_queue_.try_dequeue(co)) {
    }

    cleanFinishedCoroutines();
}

void Scheduler::setLocalScheduler(std::shared_ptr<Scheduler> scheduler) {
    if (!localScheduler_) {
        localScheduler_ = std::move(scheduler);
    }
}

std::shared_ptr<Scheduler> Scheduler::getLocalScheduler() {
    if (!localScheduler_) {
        localScheduler_ = std::make_shared<Scheduler>();
    }
    return localScheduler_;
}

std::shared_ptr<Scheduler> Scheduler::getLocalSchedulerAsyncSignalSafe() {
    return localScheduler_;
}

void Scheduler::clearLocalScheduler() {
    localScheduler_.reset();
}
