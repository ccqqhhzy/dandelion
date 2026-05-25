// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __STOPPABLE_H__
#define __STOPPABLE_H__


#include <atomic>

namespace dandelion
{

class Stoppable 
{
public:
    Stoppable() : running_(true) {}

    Stoppable(const Stoppable&) = delete;
    Stoppable& operator=(const Stoppable&) = delete;

    Stoppable(Stoppable&&) = delete;
    Stoppable& operator=(Stoppable&&) = delete;


    virtual void run() = 0;

    void operator() () {
        run();
    }

    bool stopRequested() {
        return !running_.load(std::memory_order_acquire);
    }

    void stop() {
        running_.store(false, std::memory_order_release);
    }

private:
    std::atomic<bool> running_{true};
};

} // namespace
#endif // __STOPPABLE_H__