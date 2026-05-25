// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <unistd.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/epoll.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <assert.h>
#include <sys/time.h>
#include <chrono>

#include "poller.h"
#include "common/log.h"
#include "compiler.h"


using namespace dandelion;
using namespace std::chrono;

Poller::Poller() 
    : epollfd_(-1), 
      wait_time_ms_(10), 
      active_event_num_(0) {
    epollfd_ = ::epoll_create(1024);
    if (epollfd_ < 0) {
        LOG_ERROR("epoll_create failed! err:{}", strerror(errno));
        ::exit(EXIT_FAILURE);
    }
}

Poller::~Poller() {
    ::close(epollfd_);
    epollfd_ = -1; 
}

void Poller::setFdReadCallback(int fd, const EventCallback& cb, void* arg) {
    event_item_map_[fd].fd = fd;
    event_item_map_[fd].read_callback = cb;
    event_item_map_[fd].read_arg = arg;
}

void Poller::setFdWriteCallback(int fd, const EventCallback& cb, void* arg) {
    event_item_map_[fd].fd = fd;
    event_item_map_[fd].write_callback = cb;
    event_item_map_[fd].write_arg = arg;
}

bool Poller::addFd(int fd, int events) {
    if (event_item_map_.find(fd) == event_item_map_.end()) {
        return false;
    }

    struct epoll_event ee;
    memset(&ee, 0, sizeof(ee));
    ee.data.ptr = &(event_item_map_[fd]);

    if (events & EV_READ)
        ee.events |= EPOLLIN|EPOLLET;
    if (events & EV_WRITE)
        ee.events |= EPOLLOUT|EPOLLET;

    int ret = epoll_ctl(epollfd_, EPOLL_CTL_ADD, fd, &ee);
    if (ret < 0) {
        LOG_ERROR("epoll_ctl failed, err:%s", strerror(errno));
        return false;
    }

    event_item_map_[fd].fd = fd;
    event_item_map_[fd].events |= events;
    ++active_event_num_;

    return true;
}

bool Poller::delFd(int fd) {
    if (event_item_map_.find(fd) == event_item_map_.end()) {
        return false;
    }

    struct epoll_event ee;
    ee.events = 0;
    ee.data.ptr = &(event_item_map_[fd]);

    int ret = epoll_ctl(epollfd_, EPOLL_CTL_DEL, fd, &ee);
    if (ret < 0) {
        LOG_ERROR("epoll_ctl failed, err:{}", strerror(errno));
        return false;
    }

    event_item_map_[fd].events = 0;
    --active_event_num_;

    return true;
}

bool Poller::alterEvent(int fd, int events) {
    if (event_item_map_.find(fd) == event_item_map_.end()) {
        return false;
    }

    int new_event = 0;
    if (events & EV_READ)
        new_event |= EPOLLIN;
    if (events & EV_WRITE)
        new_event |= EPOLLOUT;

    struct epoll_event ee;
    ee.data.ptr = &(event_item_map_[fd]);
    ee.events = new_event;

    int ret = epoll_ctl(epollfd_, EPOLL_CTL_MOD, fd, &ee);
    if (ret < 0) {
        LOG_ERROR("alterEvent failed, err:{}", strerror(errno));
        return false;
    }

    event_item_map_[fd].events = new_event;

    return true;
}

bool Poller::addEvent(int fd, int events) {
    if (event_item_map_.find(fd) == event_item_map_.end()) {
        return false;
    }

    struct epoll_event ee;
    ee.data.ptr = &(event_item_map_[fd]);
    
    if (events & EV_READ)
        ee.events |= EPOLLIN;
    if (events & EV_WRITE)
        ee.events |= EPOLLOUT;

    int ret = epoll_ctl(epollfd_, EPOLL_CTL_MOD, fd, &ee);
    if (ret < 0) {
        LOG_ERROR("alterEvent failed, err:{}", strerror(errno));
        return false;
    }

    event_item_map_[fd].events |= events;

    return true;
}

bool Poller::delEvent(int fd, int events) {
    if (event_item_map_.find(fd) == event_item_map_.end()) {
        return false;
    }

    struct epoll_event ee;
    ee.data.ptr = &(event_item_map_[fd]);
    
    if (events & EV_READ)
        ee.events &= ~EPOLLIN;
    if (events & EV_WRITE)
        ee.events &= ~EPOLLOUT;

    int ret = epoll_ctl(epollfd_, EPOLL_CTL_MOD, fd, &ee);
    if (ret < 0) {
        LOG_ERROR("alterEvent failed, err:{}", strerror(errno));
        return false;
    }

    event_item_map_[fd].events &= ~events;

    return true;
}

bool Poller::addTimer(uint64_t interval_ms, bool repeat,
                      const EventCallback& cb, void* arg) {
    uint64_t now = getCurrentTimeMillis();
    TimerEventItem item;
    item.expiration = now + interval_ms;
    item.interval = interval_ms;
    item.repeat = repeat;
    item.callback = cb;
    item.arg = arg;

    {
        std::lock_guard<std::mutex> lock(timer_mutex_);
        timer_queue_.push(item);
    }

    return true;
}

uint64_t Poller::getCurrentTimeMillis() const {
    return duration_cast<milliseconds>(
            steady_clock::now().time_since_epoch()
        ).count();
}

void Poller::dispatchEvents() {
    fire_event_list_.clear();

    poll(wait_time_ms_, fire_event_list_);

    handleFireEvent(fire_event_list_);

    checkTimers();    
}

bool Poller::poll(int timeout, FireEventList& fire_event_list) {
    static __thread std::vector<struct epoll_event> epoll_result_list;
    int max_event_num = active_event_num_ > 0 ? active_event_num_ : 32;
    if (epoll_result_list.size() < static_cast<size_t>(max_event_num)) {
        epoll_result_list.resize(max_event_num);
    }

    const int ret_num = ::epoll_wait(epollfd_, epoll_result_list.data(), 
                                     max_event_num, timeout);

    if (ret_num < 0) {
        if (errno != EINTR) {
            LOG_ERROR("epoll_wait failed, err:{}", strerror(errno));
            return false;
        }
    }

    for (int i = 0; i < ret_num; ++i) {
        EventItem* fire_event = static_cast<EventItem*>(
            epoll_result_list[i].data.ptr);

        if (epoll_result_list[i].events & (EPOLLIN)) {
            fire_event->events |= EV_READ;
        }
        if (epoll_result_list[i].events & EPOLLOUT) {
            fire_event->events |= EV_WRITE;
        }
        if (epoll_result_list[i].events & (EPOLLERR | EPOLLHUP)) {
            fire_event->events |= EV_READ | EV_WRITE;
        }

        fire_event_list.push_back(fire_event);
    }

    return true;
}

void Poller::handleFireEvent(const FireEventList& fire_event_list) {
    EventItem* ev = nullptr;
    for (size_t i = 0; i < fire_event_list.size(); ++i) {
        ev = fire_event_list[i];

        if (ev->events & EV_READ) {
            if (ev->read_callback) {
                ev->read_callback(ev->fd, ev->events, ev->read_arg);
            }
        }

        if (ev->events & EV_WRITE) {
            if (ev->write_callback) {
                ev->write_callback(ev->fd, ev->events, ev->write_arg);
            }
        }
    }
}

void Poller::checkTimers() {
    std::lock_guard<std::mutex> lock(timer_mutex_);
    uint64_t now = getCurrentTimeMillis();

    while (!timer_queue_.empty() && timer_queue_.top().expiration <= now) {
        TimerEventItem item = timer_queue_.top();
        timer_queue_.pop();

        if (item.callback) {
            // fd=-1 : means timer event
            item.callback(-1, EV_TIMER, item.arg);
        }

        if (item.repeat) {
            item.expiration = now + item.interval;
            timer_queue_.push(item);
        }
    }
}
