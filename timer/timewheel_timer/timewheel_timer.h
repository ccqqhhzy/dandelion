// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __TIMEWHEEL_TIMER_H__
#define __TIMEWHEEL_TIMER_H__ 

#include <vector>
#include <list>
#include <queue>
#include <atomic>
#include <functional>
#include <thread>
#include <memory>

#include "common/stoppable.h"
#include "common/resource_pool.h"
#include "common/concurrentqueue.h"


namespace dandelion {


class TimeWheelTimer : public Stoppable {
public:
    struct Task {
        uint64_t id;
        uint64_t expire_time;
        std::function<void()> callback;
        bool is_repeat;
        uint64_t interval;
        std::atomic<bool> cancel{false};
    };

    explicit TimeWheelTimer(size_t pool_capacity,
                            size_t level1_size, 
                            size_t level2_size, 
                            size_t level3_size,
                            uint32_t tick_ms);
    virtual ~TimeWheelTimer();

    void start();
    virtual void run() override;
    void stop();

    std::shared_ptr<TimeWheelTimer::Task> schedule(uint64_t delay_ms,
                                                   std::function<void()> cb,
                                                   bool is_repeat = false);

    void cancel(const std::shared_ptr<TimeWheelTimer::Task>& task);

private:
    using Bucket = std::list<std::shared_ptr<Task>>;

    void clearAllTasks();
    bool addTimerFd();
    bool tick();
    void advanceTimeWheel();
    void handleExpiredTasks();
    inline uint64_t generateTaskId();
    void addTaskFromPendingQueue();
    void addTaskFromMigrateQueue();
    void addTask(const std::shared_ptr<TimeWheelTimer::Task>& task,
                 uint64_t delay_ms);
    void processBucket(Bucket& bucket, bool is_level1 = false);


    std::shared_ptr<ResourcePool<Task>> task_pool_;

    std::vector<Bucket> level1_;
    std::vector<Bucket> level2_;
    std::vector<Bucket> level3_;

    size_t level1_size_;
    size_t level2_size_;
    size_t level3_size_;

    // at least 15ms
    uint32_t tick_;

    // current index per level
    size_t level1_index_ = 0;
    size_t level2_index_ = 0;
    size_t level3_index_ = 0;

    // current timestamp（ms）
    std::atomic<uint64_t> current_time_{0};
    std::atomic<uint64_t> task_id_{1};

    moodycamel::ConcurrentQueue<std::shared_ptr<Task>> pending_tasks_;
    
    std::queue<std::shared_ptr<Task>> migrate_tasks_;

    std::thread thread_;

    int epollfd_;
    int timerfd_;
    double cpu_freq_;
};

} // namespace dandelion

#endif // __TIMEWHEEL_TIMER_H__