// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __WATCHER_H__
#define __WATCHER_H__ 

#include <vector>
#include <unordered_map>
#include <thread>
#include <atomic>

#include "codec.h"
#include "poller.h"
#include "option.h"
#include "common/resource_pool.h"
#include "common/stoppable.h"
#include "dispatcher_base/dispatcher_traits.h"


namespace dandelion {

using NewConnectionCallback = std::function<void(const NewConnectionInfo&)>;

class Watcher : public Stoppable {
public:
    explicit Watcher(const ServerOption& opt);
    virtual ~Watcher();

    void setNewConnectionCallback(NewConnectionCallback callback);

    virtual void run(void) override;

    void start();

private:
    void prepare();
    bool listenOnAddress(int family, const char* ip, uint16_t port, 
                         int& listenfd);

    void onAccept(int fd, int events, void* arg);
    void onReadSigPipeFd(int fd, int events, void* arg);

    static void setInstance(Watcher* instance) {
        instance_ = instance;
    }
    static void sigHandler(int signo);


    ServerOption opt_;
    int listenfd_;

    std::shared_ptr<Poller> poller_;

    std::thread thread_;

    NewConnectionCallback new_connection_callback_;

    // create pipe for signal event
    // sig_pipe_fd_[1] writen by sigHandler(SIGTERM)
    // sig_pipe_fd_[0] read by watcher to check whether should exit
    int sig_pipe_fd_[2];
    // static instance for register signal handler
    static Watcher* instance_;
};

} // namespace dandelion

#endif // __WATCHER_H__