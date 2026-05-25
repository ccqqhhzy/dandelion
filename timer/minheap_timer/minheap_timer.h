// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __MINHEAP_TIMER_H__
#define __MINHEAP_TIMER_H__ 

#include <thread>
#include <functional>
#include <chrono>
#include <atomic>

#include "heap.h"
#include "common/resource_pool.h"
#include "common/stoppable.h"


namespace dandelion {

using TimerCallback = std::function<void()>;

class MinHeapTimer;

class TimerTask {
public:
    TimerTask() = default;

    void init(uint64_t delay_ms, TimerCallback cb, bool is_repeat = false) {
        delay_ms_ = delay_ms;
        is_repeat_ = is_repeat;
        callback_ = cb;
        heap_node_.setIdx(-1);
        expiration_ = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
            ).count() + delay_ms;
        cancel_.store(false, std::memory_order_release);
    }

    int32_t getIdx() const { return heap_node_.getIdx(); }
    void setIdx(int32_t idx) { heap_node_.setIdx(idx); }

    uint64_t getExpiration() const { return expiration_; }
    void setExpiration(uint64_t expiration) { expiration_ = expiration; }
    
    bool isRepeat() const { return is_repeat_; }
    void updateExpiration() { expiration_ += delay_ms_; }

    bool isCancel() const { return cancel_.load(std::memory_order_acquire); }
    void setCancel() { cancel_.store(true, std::memory_order_release); }

    friend class MinHeapTimer;
private:
    uint64_t delay_ms_;
    bool is_repeat_;
    TimerCallback callback_;

    HeapNode heap_node_;
    uint64_t expiration_;

    std::atomic<bool> cancel_{false};
};

class Greater {
public:
    bool operator()(const std::shared_ptr<TimerTask>& lhs, 
                    const std::shared_ptr<TimerTask>& rhs) const {
        return lhs->getExpiration() > rhs->getExpiration();
    }
};


class MinHeapTimer : public Stoppable {
      //public std::enable_shared_from_this<MinHeapTimer> { 
public:
    explicit MinHeapTimer(size_t pool_capacity);
    virtual ~MinHeapTimer();

    void start();
    virtual void run() override;
    void stop();

    std::shared_ptr<TimerTask> schedule(uint64_t delay_ms, 
                                        TimerCallback cb, 
                                        bool is_repeat = false);

    void cancel(const std::shared_ptr<TimerTask>& task);
    
    static uint64_t getNowSteadyTimestampMs();

private:          
    bool addTimerFd();
    bool tick();
    void handleExpiredTasks(const std::shared_ptr<TimerTask>& scale,
        std::vector<std::shared_ptr<TimerTask>>& vec_expire_task);

    std::shared_ptr<ResourcePool<TimerTask>> task_pool_;

    Greater greater_;
    Heap<TimerTask, Greater> min_heap_;

    std::thread thread_;

    int epollfd_;
    int timerfd_;
};


} // namespace dandelion
#endif // __MINHEAP_TIMER_H__