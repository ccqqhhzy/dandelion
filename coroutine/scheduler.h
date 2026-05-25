// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __SCHEDULER_H__
#define __SCHEDULER_H__

#include <queue>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <atomic>
#include <thread>

#include "coroutine.h"
#include "common/concurrentqueue.h"
#include "common/resource_pool.h"


namespace dandelion {


class Scheduler {
public:
    explicit Scheduler(uint32_t ready_queue_capacity = 500000);
    ~Scheduler();

    CoroutinePtr start(const std::string& name, CoFunc func);
    void yield();
    void sleep(uint64_t ms);
    void resume(CoroutinePtr co);
    void wait(CoroutinePtr co);
    void waitCond(CoCondition* cond);
    void signal(CoCondition* cond);
    void broadcast(CoCondition* cond);

    void runReadyCoroutines();

    static void setLocalScheduler(std::shared_ptr<Scheduler> scheduler);
    static std::shared_ptr<Scheduler> getLocalScheduler();
    static std::shared_ptr<Scheduler> getLocalSchedulerAsyncSignalSafe();
    static void clearLocalScheduler();

    CoroutinePtr getCurrentCoroutine() const {
        return current_co_;
    };

private:
    CoroutinePtr createCoroutine(const std::string& name, CoFunc func);
    static void routine(void* arg);
    void doYield(CoroutinePtr co, 
                 uint64_t suspend_timeout_ms, 
                 bool is_waiting = false);
    void doResume(CoroutinePtr co);
    CoroutinePtr getPendingCoroutine();

    void checkSuspendTimeout();
    uint64_t getCurrentTimeMs();

    void cleanFinishedCoroutines();
    void clean();

    enum {
        kDefaultCoroutinePoolSize = 3000,
        kDefaultSuspendTimeoutMS = 8000,
    };

    // Coroutine pool, as the first member it will be destructed at last.
    std::shared_ptr<ResourcePool<Coroutine>> coroutine_pool_;

    CoroutinePtr main_co_;
    CoroutinePtr current_co_;

    // It is thread safety to wakeup coroutine with signal() 
    // and enqueue the coroutine to ready queue by timer thread.
    moodycamel::ConcurrentQueue<CoroutinePtr> ready_queue_;

    // Asending order
    class Compare {
    public:
        bool operator() (const CoroutinePtr& l, const CoroutinePtr& r) const {
            if (l->suspended_ready_time_ != r->suspended_ready_time_) {
                return l->suspended_ready_time_ < r->suspended_ready_time_;
            }
            return l.get() < r.get();
        }
    };
    std::set<CoroutinePtr, Compare> suspend_set_;
    uint64_t suspend_timeout_ms_;

    std::queue<CoroutinePtr> finished_queue_;

    static thread_local std::shared_ptr<Scheduler> localScheduler_;
};

} // namespace dandelion

#endif // __SCHEDULER_H__