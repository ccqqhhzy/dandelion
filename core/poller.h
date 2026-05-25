// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __POLLER_H__
#define __POLLER_H__

#include <stdint.h>
#include <functional>
#include <vector>
#include <mutex>
#include <queue>
#include <unordered_map>
#include <memory>


namespace dandelion {

enum EpollEvent {
    EV_READ  = 0X0001,
    EV_WRITE = 0X0002,
    EV_TIMER = 0X0004,
};

using EventCallback = std::function<void (int, int, void*)>;

struct EventItem {
    int fd;
    int events;
    EventCallback read_callback;
    EventCallback write_callback;
    void* read_arg;
    void* write_arg;

    EventItem() : fd(-1), events(0), read_arg(nullptr), write_arg(nullptr) {}
};

struct TimerEventItem {
    uint64_t expiration; // ms
    uint64_t interval;   // ms
    bool repeat;
    EventCallback callback;
    void* arg;

    bool operator < (const TimerEventItem& other) const {
         // min-heap
        return expiration > other.expiration;
    }
};

class Poller {
public:
    using EventItemMap = std::unordered_map<int, EventItem>;
    using FireEventList = std::vector<EventItem*>;
    using EpollResultList = std::vector<struct epoll_event>;

    explicit Poller();
    Poller(Poller&&) = delete;
    ~Poller();

    void setFdReadCallback(int fd, const EventCallback& cb, void* arg);
    void setFdWriteCallback(int fd, const EventCallback& cb, void* arg);

    bool addFd(int fd, int events);
    bool delFd(int fd);

    bool alterEvent(int fd, int events);
    bool addEvent(int fd, int events);
    bool delEvent(int fd, int events);

    bool addTimer(uint64_t interval_ms, bool repeat, 
        const EventCallback& cb, void* arg);

    void dispatchEvents();

    void setWaitTime(int timeout) { wait_time_ms_ = timeout; }
    
private:
    bool poll(int timeout, FireEventList& fire_event_list);
    void handleFireEvent(const FireEventList& fire_event_list);
    void checkTimers();
    uint64_t getCurrentTimeMillis() const;

    int epollfd_;
    int wait_time_ms_;
    uint32_t active_event_num_;

    EventItemMap event_item_map_;

    FireEventList fire_event_list_;

    // timer: min-heap
    std::mutex timer_mutex_;
    std::priority_queue<TimerEventItem> timer_queue_;
};


} // namespace dandelion
#endif // __POLLER_H__

