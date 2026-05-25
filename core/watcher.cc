// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <cassert>
#include <sys/epoll.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <sys/prctl.h>

#include "watcher.h"
#include "connection.h"
#include "compiler.h"
#include "socket.h"
#include "common/log.h"
#include "common/util.h"


using namespace std;
using namespace dandelion;


Watcher* Watcher::instance_ = nullptr;

Watcher::Watcher(const ServerOption& opt)
    : opt_(opt), 
      listenfd_(-1),
      poller_(new Poller()) {
    sig_pipe_fd_[0] = -1;
    sig_pipe_fd_[1] = -1;
}

Watcher::~Watcher() {
    // catch signal to stop()， so don't call stop() at here.
    if (thread_.joinable()) {
        thread_.join();
    }

    if (sig_pipe_fd_[0] > 0) close(sig_pipe_fd_[0]);
    if (sig_pipe_fd_[1] > 0) close(sig_pipe_fd_[1]);
    if (listenfd_ > 0) close(listenfd_);
}

void Watcher::setNewConnectionCallback(NewConnectionCallback callback) {
    new_connection_callback_ = callback;
}

void Watcher::start() {
    prepare();

    thread_ = std::thread( [&]() { this->run(); } );
}

void Watcher::run() {
    while (!stopRequested()) {
        poller_->dispatchEvents();
    }
}

void Watcher::prepare() {
    poller_->setWaitTime(10);

    // listen port
    const char *ip = opt_.service_addr_option_.ip.c_str();
    uint16_t port = opt_.service_addr_option_.port;
    int family = opt_.service_addr_option_.is_ipv6 ? AF_INET6 : AF_INET;

    if (!listenOnAddress(family, ip, port, listenfd_)) {
        LOG_ERROR("listenOnAddress failed, ip:{}, port:{}", ip, port);
        ::exit(EXIT_FAILURE);
    }

    poller_->setFdReadCallback(listenfd_,
        std::bind(&Watcher::onAccept, this, std::placeholders::_1, 
            std::placeholders::_2, std::placeholders::_3), this);
    poller_->addFd(listenfd_, EV_READ);

    LOG_INFO("listen ok, ip:{},port:{},fd:{}", ip, port, listenfd_);

    // create pipe for signal event
    if (-1 == socketpair(AF_LOCAL, SOCK_STREAM, 0, sig_pipe_fd_)) {
        LOG_ERROR("socketpair failed, err:{}", strerror(errno));
        return;
    }

    Util::setFdFlag(sig_pipe_fd_[0], O_NONBLOCK);
    Util::setFdFlag(sig_pipe_fd_[1], O_NONBLOCK);

    poller_->setFdReadCallback(sig_pipe_fd_[0],
        std::bind(&Watcher::onReadSigPipeFd, this, std::placeholders::_1, 
            std::placeholders::_2, std::placeholders::_3), this); 
    poller_->addFd(sig_pipe_fd_[0], EV_READ);

    setInstance(this);
    Util::registerSignal(SIGTERM, sigHandler);
    Util::registerSignal(SIGINT, sigHandler);
}

bool Watcher::listenOnAddress(int family, const char* ip, uint16_t port, 
                              int& listenfd) {
    int fd = socket(family, SOCK_STREAM, 0);

    Socket::setReuseAddr(fd);

    if (AF_INET == family) {
        struct sockaddr_in sa = {};
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);
        inet_pton(AF_INET, ip, &sa.sin_addr);

        if (::bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            LOG_ERROR("IPv4 bind failed, fd:{},err:{}", fd, strerror(errno));
            return false;
        }
    } else if (family == AF_INET6) {
        struct sockaddr_in6 sa6 = {};
        sa6.sin6_family = AF_INET6;
        sa6.sin6_port = htons(port);
        inet_pton(AF_INET6, ip, &sa6.sin6_addr);

        if (::bind(fd, (struct sockaddr*)&sa6, sizeof(sa6)) < 0) {
            LOG_ERROR("IPv6 bind failed, fd:{},err:{}", fd, strerror(errno));
            return false;
        }
    } else {
        LOG_ERROR("unknown family:{}", family);
        return false;
    }

    if (::listen(fd, 4096) < 0) {
        LOG_ERROR("listen failed, fd:{},err:{}", fd, strerror(errno));
        return false;
    }

    listenfd = fd;
    Socket::setNonBlocking(listenfd);

    return true;
}

void Watcher::onAccept(int fd, int events, void* arg) {
    while (true) {
        struct sockaddr_storage clientAddr;
        socklen_t addrLen = sizeof(clientAddr);

        int acceptfd = ::accept(fd, (struct sockaddr*)&clientAddr, &addrLen);
        if (acceptfd < 0) {
            if (EAGAIN == errno || EWOULDBLOCK == errno) {
                return;
            } else if (EINTR == errno) {
                continue;
            } else {
                LOG_ERROR("accept failed! listedfd:{},err:{}",
                    fd, strerror(errno));
                continue;
            }
        }

        NewConnectionInfo new_conn;
        new_conn.fd = acceptfd;
        new_conn.family = clientAddr.ss_family;
    
        if (clientAddr.ss_family == AF_INET) {
            struct sockaddr_in *sin = (struct sockaddr_in *)&clientAddr;
            inet_ntop(AF_INET, &sin->sin_addr, new_conn.remote_addr.ip, 
                      AddrInfo::IP_SIZE);
            new_conn.remote_addr.port = ntohs(sin->sin_port);
        } else if (clientAddr.ss_family == AF_INET6) {
            struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&clientAddr;
            inet_ntop(AF_INET6, &sin6->sin6_addr, new_conn.remote_addr.ip, 
                      AddrInfo::IP_SIZE);
            new_conn.remote_addr.port = ntohs(sin6->sin6_port);
        }

        if (new_connection_callback_) {
            new_connection_callback_(new_conn);
        }
        
        LOG_INFO("accept ok! acceptfd:{},remote ip:{},port:{}", 
            acceptfd, new_conn.remote_addr.ip, new_conn.remote_addr.port);
    }
}

void Watcher::onReadSigPipeFd(int fd, int events, void* arg) {
    char buf[1] = {0};
    FdError fd_err = FdError::None;
    ssize_t rlen = Connection::myRecv(fd, buf, sizeof(buf), fd_err);

    for (ssize_t i = 0; i < rlen; ++i) {
        switch (buf[i]) {
            case SIGTERM:
            case SIGINT:    
                stop();
                LOG_INFO("catch SIGTERM or SIGINT, signal:{}", 
                    static_cast<int>(buf[i]));
                break;
            default:
                break;
        }
    }
}

void Watcher::sigHandler(int signo) {
    if (!instance_) {
        return;
    }

    int save_errno = errno;
    int fd = instance_->sig_pipe_fd_[1];
    if (-1 == ::send(fd, (char*)&signo, 1, 0)) {
        LOG_ERROR("send failed, sig_pipe_fd_:{}, err:{}", fd, strerror(errno));
    }
    errno = save_errno;
}
