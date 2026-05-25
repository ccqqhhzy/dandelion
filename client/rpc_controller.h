// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __RPC_CONTROLLER_H__
#define __RPC_CONTROLLER_H__ 

#include <atomic>
#include <memory>
#include <mutex>
#include <condition_variable>

#include "common/resource_pool.h"
#include "coroutine/scheduler.h"


namespace dandelion {


class RpcController { 
public:
    RpcController() : request_id_(0) {
        reset();
    }

    void setRequestId(uint64_t request_id) {
        request_id_ = request_id;
    }

    uint64_t getRequestId() const {
        return request_id_;
    }

    void setScheduler(std::shared_ptr<Scheduler> scheduler) {
        scheduler_ = std::move(scheduler);
    }

    void coSetTimeout() {
        if (!completed_.exchange(true)) {
            result_ = nullptr;

            if (scheduler_) {
                scheduler_->signal(&cond_);
            }
        }
    }

    template <typename T>
    void coSetResult(std::shared_ptr<T> result) {
        if (!completed_.exchange(true)) {
            result_ = std::static_pointer_cast<void>(result);

            if (scheduler_) {
                scheduler_->signal(&cond_);
            }
        }
    }

    template <typename T>
    std::shared_ptr<T> coWaitResult() {
        if (scheduler_) {
            while (!completed_.load()) {
                scheduler_->waitCond(&cond_);
            }
        }
        return std::static_pointer_cast<T>(result_);
    }

    void reset() {
        request_id_ = 0;
        completed_.store(false);
        result_.reset();

        if (scheduler_) {
            scheduler_->broadcast(&cond_);
        }
        std::queue<CoroutinePtr> empty;
        cond_.waiter.swap(empty);
        scheduler_ = nullptr;
    }

    bool isCompleted() const { 
        return completed_.load();
    }

private:
    uint64_t request_id_;
    std::atomic<bool> completed_{false};
    std::shared_ptr<void> result_;

    std::shared_ptr<Scheduler> scheduler_;
    CoCondition cond_;
};


} // namespace dandelion
#endif // __RPC_CONTROLLER_H__