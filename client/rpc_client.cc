// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <chrono>

#include "rpc_client.h"
#include "core/socket.h"
#include "common/log.h"
#include "heartbeat.pb.h"

using namespace std::chrono;

namespace dandelion {

std::atomic<uint64_t> RpcClient::request_id_counter_{0};
std::once_flag RpcClient::init_flag_;

RpcClient::RpcClient(std::shared_ptr<Worker> worker, 
                     const ClientOption& client_opt,
                     const CommonOption& common_opt)
    : worker_(std::move(worker)), 
      client_option_(client_opt),
      common_option_(common_opt),
      conn_(nullptr),
      status_(Status::Retrying),
      fail_count_(0),
      unhealthy_time_(0),
      retry_connect_count_(0) {
    bool ret = connect();
    if (ret) {
        status_ = Status::Healthy;
        fail_count_ = 0;
        unhealthy_time_ = 0;
        retry_connect_count_ = 0;
    }
}

RpcClient::~RpcClient() {
    if (conn_) {
        auto worker = worker_.lock();
        if (!worker) {
            return;
        }
        auto poller = worker->getPoller();
        poller->delEvent(conn_->getFd(), EV_READ);
    }
}

void RpcClient::initializeCounter() {
    auto now = std::chrono::high_resolution_clock::now();
    auto duration = now.time_since_epoch();
    auto nanoseconds = std::chrono::duration_cast<
        std::chrono::nanoseconds>(duration).count();
    request_id_counter_.store(static_cast<uint64_t>(nanoseconds));
}

uint64_t RpcClient::generateRequestId() {
    std::call_once(init_flag_, &RpcClient::initializeCounter);
    return ++request_id_counter_;
}

bool RpcClient::ok() const {
    return conn_ && conn_->isOk();
}

bool RpcClient::connect() {
    std::string host = client_option_.target_service.ip;
    std::string port = std::to_string(client_option_.target_service.port);
    int timeout_ms = client_option_.connect_timeout_ms;

    int fd = connect(host, port, timeout_ms);
    if (fd < 0) {
        LOG_ERROR("connect failed! target service:{}, host:{}, port:{}",
            client_option_.target_service.service_name, host, port);
        return false;
    }

    struct sockaddr_in ss;
    socklen_t ss_len = sizeof(ss);
    if (getsockname(fd, (struct sockaddr *)&ss, &ss_len) < 0) {
        LOG_ERROR("getsockname failed! err:{}, host:{}, port:{}", 
            strerror(errno), host, port);
        close(fd);
        return false;
    }

    if (!conn_) {
        conn_ = std::make_shared<Connection>();
    } else {
        conn_->reset();
    }
    conn_->setFd(fd);
    conn_->setStatus(ConnStatus::Ok);
    conn_->setEnableChecksum(common_option_.enable_checksum);

    AddrInfo* remoteAddr = conn_->getRemoteAddr();
    strncpy(remoteAddr->ip, host.c_str(), sizeof(remoteAddr->ip) - 1);
    remoteAddr->port = atoi(port.c_str());

    AddrInfo* localAddr = conn_->getLocalAddr();
    memcpy(localAddr->ip, &ss.sin_addr, sizeof(ss.sin_addr));
    localAddr->port = ntohs(ss.sin_port);

    LOG_INFO("connect ok,local service:{},ip:{},port:{}", 
        client_option_.target_service.service_name, 
        localAddr->ip, localAddr->port);

    return registerReadEvent(conn_);
}

int RpcClient::connect(const std::string& host, const std::string& port,
                       int timeout_ms) {
    struct addrinfo hints;
    struct addrinfo *result, *rp;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;     // IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM; // TCP
    hints.ai_protocol = IPPROTO_TCP;

    // parse addr
    int error_code = getaddrinfo(host.c_str(), port.c_str(), &hints, &result);
    if (error_code != 0) {
        LOG_ERROR("getaddrinfo failed, err:{}", gai_strerror(error_code));
        return -1;
    }

    int sockfd = -1;
    for (rp = result; rp != nullptr; rp = rp->ai_next) {
        sockfd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (sockfd == -1) {
            continue;
        }

        Socket::setNonBlocking(sockfd);

        int ret = ::connect(sockfd, rp->ai_addr, rp->ai_addrlen);
        if (ret == 0) {
            // succ to conn
            freeaddrinfo(result);
            return sockfd;
        } else if (errno == EINPROGRESS) {
            if (!waitConnect(sockfd, timeout_ms, host, port)) {
                close(sockfd);
                sockfd = -1;
                continue;
            }

            break;
        } else {
            // other error
            close(sockfd);
            sockfd = -1;
            LOG_ERROR("Connect failed, errno:{},host:{},port:{}",
                strerror(errno), host, port);
            continue;
        }
    }

    freeaddrinfo(result);

    return sockfd;
}

bool RpcClient::waitConnect(int sockfd, int timeout_ms,
        const std::string& host, const std::string& port) {
    auto worker = worker_.lock();
    if (!worker) {
        return waitConnectByPoll(sockfd, timeout_ms, host, port);
    }
    
    auto scheduler = worker->getScheduler();
    if (!scheduler) {
        return waitConnectByPoll(sockfd, timeout_ms, host, port);
    }

    auto controller = worker->getRpcController();
    if (!controller) {
        return waitConnectByPoll(sockfd, timeout_ms, host, port);
    }

    controller->reset();
    controller->setScheduler(scheduler);

    // register writeable event
    auto poller = worker->getPoller();
    poller->setFdWriteCallback(sockfd,
        [controller, sockfd](int fd, int events, void* arg) {
            auto result = std::make_shared<int>(-1);
            int so_error;
            socklen_t len = sizeof(so_error);
            if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &so_error, &len) == 0
                    && so_error == 0) {
                result = std::make_shared<int>(sockfd);
            } else {
                LOG_ERROR("getsockopt, sockfd:{},so_error:{}", sockfd, so_error);
            }

            if (controller) {
                controller->coSetResult<int>(result);
            }
        }, 
        nullptr);
    poller->addFd(sockfd, EV_WRITE);

    auto timer_task = common_option_.timer->schedule(timeout_ms, 
        [controller]() {
            if (controller) {
                controller->coSetTimeout();
            }
        });
    
    auto result = controller->coWaitResult<int>();

    poller->delFd(sockfd);

    // timeout
    if (!result) {
        LOG_ERROR("connect timeout, sockfd:{},timeout_ms:{},host:{},port:{}",
            sockfd, timeout_ms, host, port);
        return false;
    }

    common_option_.timer->cancel(timer_task);

    return result && *result.get() > 0;
}

bool RpcClient::waitConnectByPoll(int sockfd, int timeout_ms,
        const std::string& host, const std::string& port) {
    struct pollfd pfd;
    pfd.fd = sockfd;
    pfd.events = POLLOUT;

    int ret = ::poll(&pfd, 1, timeout_ms);

    if (ret == 0) {
        // timeout
        LOG_ERROR("connect poll timeout, host:{},port:{}", host, port);
        return false;
    } else if (ret < 0) {
        LOG_ERROR("connect poll failed, errno:{},host:{},port:{}",
            strerror(errno), host, port);
        return false;
    }

    int so_error = 0;
    socklen_t len = sizeof(so_error);
    if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &so_error, &len) == 0
            && so_error == 0) {
        return true;
    }

    LOG_ERROR("connect getsockopt failed, errno:{},host:{},port:{}",
        strerror(so_error), host, port);

    return false;
}

bool RpcClient::registerReadEvent(const std::shared_ptr<Connection>& conn) {
    auto worker = worker_.lock();
    if (!worker) {
        return false;
    }

    auto poller = worker->getPoller();
    auto client_fd = conn->getFd();

    poller->setFdReadCallback(client_fd, 
        [worker, conn, client_fd](int fd, int events, void* arg) {
            worker->onRead(client_fd, events, conn);
        }, 
    nullptr);
        
    return poller->addFd(client_fd, EV_READ);
}

void RpcClient::coKeepAlive() {
    if (status_ == Status::Healthy || status_ == Status::Unhealthy) {
        HeartbeatReq req;
        req.set_timestamp(time(nullptr));
        req.set_type(HeartbeatType::Ping);

        std::shared_ptr<HeartbeatRsp> rsp;
        auto result = coSyncCall<HeartbeatReq, 
                                 HeartbeatRsp, 
                                 ProtocolType::ProtoBuf>(
            req, rsp, client_option_.heartbeat_req_timeout_ms);
                                
        if (result.error_code == RpcErrorCode::Success) {
            status_ = Status::Healthy;
            fail_count_ = 0;
            unhealthy_time_ = 0;
            retry_connect_count_ = 0;
        } else if (result.error_code == RpcErrorCode::Timeout) {
            ++fail_count_;
            if (fail_count_ >= client_option_.heartbeat_max_fail_count) {
                status_ = Status::Unhealthy;
                if (0 == unhealthy_time_) {
                    unhealthy_time_ = duration_cast<milliseconds>(
                        steady_clock::now().time_since_epoch()).count();
                }
            }
            LOG_INFO("heartbeat timeout,target service:{},host:{},port:{}",
                client_option_.target_service.service_name,
                std::string(client_option_.target_service.ip),
                client_option_.target_service.port);
        } else if (result.error_code == RpcErrorCode::SendFailed) {
            status_ = Status::Retrying;
        }
    }

    if (status_ == Status::Unhealthy) {
        uint64_t now = duration_cast<milliseconds>(
            steady_clock::now().time_since_epoch()).count();
        if (now - unhealthy_time_ >= client_option_.unhealthy_duration_ms) {
            status_ = Status::Retrying;
        }
    }

    if (status_ == Status::Retrying) {
        retry_connect_count_++;
        bool ret = false;
        if (retry_connect_count_ <= client_option_.max_reconnect_count) {
            ret = connect();
            if (ret) {
                status_ = Status::Healthy;
                fail_count_ = 0;
                unhealthy_time_ = 0;
                retry_connect_count_ = 0;
            }
            LOG_INFO("reconnect ret:{},target service:{},host:{},port:{}",
                ret, client_option_.target_service.service_name,
                std::string(client_option_.target_service.ip),
                client_option_.target_service.port);
        }
    }
}

} // namespace dandelion