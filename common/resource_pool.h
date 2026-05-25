// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __RESOURCE_POOL_H__
#define __RESOURCE_POOL_H__


#include <queue>
#include <vector>
#include <memory>
#include <mutex>
#include <exception>
#include <unistd.h>
#include <cstring> 
#include "log.h"
#include "concurrentqueue.h"


namespace dandelion {


template<typename T>
class ResourcePool : public std::enable_shared_from_this<ResourcePool<T>> {
public:
    explicit ResourcePool(size_t max_pool_size,
                          size_t batch_recycle_size = 64)
        : max_pool_size_(max_pool_size),
          batch_recycle_size_(batch_recycle_size),
          current_total_(0),
          available_queue_(max_pool_size),
          recycle_queue_(max_pool_size) {
    }

    ~ResourcePool() = default;

    std::shared_ptr<T> get();

    void doRecycle();

private:
    void doRecycle(size_t batch_recycle_size);
    void enqueueRecycle(T* p);

    size_t max_pool_size_;
    size_t batch_recycle_size_;

    std::atomic<size_t> current_total_{0};
    moodycamel::ConcurrentQueue<std::unique_ptr<T>> available_queue_;
    
    moodycamel::ConcurrentQueue<std::unique_ptr<T>> recycle_queue_;
};

template<typename T>
std::shared_ptr<T> ResourcePool<T>::get() {
    std::unique_ptr<T> obj;

    if (available_queue_.try_dequeue(obj)) {
        auto self = this->shared_from_this();
        return std::shared_ptr<T>(obj.release(), 
            [self](T* p) {
                if (p) self->enqueueRecycle(p);
            });
    }

    doRecycle();

    if (available_queue_.try_dequeue(obj)) {
        auto self = this->shared_from_this();
        return std::shared_ptr<T>(obj.release(), 
            [self](T* p) {
                if (p) self->enqueueRecycle(p);
            });
    }

    if (current_total_.load(std::memory_order_relaxed) >= max_pool_size_) {
        return nullptr;
    }

    try {
        current_total_.fetch_add(1, std::memory_order_release);
        auto new_obj = std::make_unique<T>();
        auto self = this->shared_from_this();
        return std::shared_ptr<T>(new_obj.release(), 
            [self](T* p) {
                if (p) self->enqueueRecycle(p);
            });
    } catch (...) {
        current_total_.fetch_sub(1, std::memory_order_release);
        return nullptr;
    }

    return nullptr;
}

template<typename T>
void ResourcePool<T>::enqueueRecycle(T* p) {
    if (!p) {
        return;
    }

    recycle_queue_.enqueue(std::unique_ptr<T>(p));
}

template<typename T>
void ResourcePool<T>::doRecycle() {
    doRecycle(batch_recycle_size_);
}

template<typename T>
void ResourcePool<T>::doRecycle(size_t batch_recycle_size) {
    std::vector<std::unique_ptr<T>> objs;
    objs.reserve(batch_recycle_size);

    std::unique_ptr<T> obj;
    while (objs.size() < batch_recycle_size 
            && recycle_queue_.try_dequeue(obj)) {
        if (obj) {
            objs.push_back(std::move(obj));
        }
    }

    if (objs.empty()) {
        return;
    }

    for (size_t i = 0; i < objs.size(); ++i) {
        if (available_queue_.size_approx() < max_pool_size_) {
            available_queue_.enqueue(std::move(objs[i]));
        }
    }
}


} // namespace dandelion

#endif // __RESOURCE_POOL_H__