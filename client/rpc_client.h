// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __CLIENT_RPC_H__
#define __CLIENT_RPC_H__

#include <string>
#include <functional>
#include <memory>
#include <atomic>
#include <future>
#include <exception>
#include <stdexcept>

#include "core/option.h"
#include "core/connection.h"
#include "core/codec.h"
#include "core/protocol.h"
#include "core/worker.h"
#include "rpc_result.h"
#include "rpc_controller.h"


namespace dandelion {

class RpcClient {
public:
    enum class Status {
        Healthy,
        Unhealthy,
        Retrying,
    };

    explicit RpcClient(std::shared_ptr<Worker> worker, 
                       const ClientOption& client_opt,
                       const CommonOption& common_opt);
    ~RpcClient();

    bool ok() const;
    Status getStatus() const { return status_; }
    void coKeepAlive();


    template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
    RpcResult coSyncCall(const REQ& req,
                         std::shared_ptr<RSP>& rsp, 
                         uint32_t timeout);

    template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
    RpcResult asyncCall(const REQ& req, uint32_t timeout,
        std::function<void(const std::shared_ptr<RSP>&)> callback);

    // future::get() will block
    //<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
    //std::future<std::shared_ptr<RSP>> asyncCall(const REQ& req,
    //                                            uint32_t timeout);

private:
    bool connect();
    int connect(const std::string& host, const std::string& port, 
        int timeout_ms);
    bool waitConnect(int sockfd, int timeout_ms,
        const std::string& host, const std::string& port);
    bool waitConnectByPoll(int sockfd, int timeout_ms,
        const std::string& host, const std::string& port);

    template<typename REQ, ProtocolType PROTO_TYPE>
    bool serialize(const REQ& req, std::string& out);

    bool registerReadEvent(const std::shared_ptr<Connection>& conn);

    static void initializeCounter();

    uint64_t generateRequestId();


    // bind with worker
    std::weak_ptr<Worker> worker_;

    ClientOption client_option_;
    CommonOption common_option_;

    std::shared_ptr<Connection> conn_;

    Status status_;
    uint32_t fail_count_;
    uint32_t unhealthy_time_;
    uint32_t retry_connect_count_;

    static std::atomic<uint64_t> request_id_counter_;
    static std::once_flag init_flag_;
};


} // namespace dandelion

#include "rpc_client.tpp"

#endif // __CLIENT_RPC_H__