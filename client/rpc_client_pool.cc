// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <chrono>

#include "rpc_client.h"
#include "rpc_client_pool.h"

using namespace dandelion;

void RpcClientPool::push(std::shared_ptr<RpcClient> client) {
    all_clients_.push_back(client);
}

void RpcClientPool::updateHealthyClients() {
    std::vector<std::shared_ptr<RpcClient>> new_healthy_clients;
    for (auto& client : all_clients_) {
        if (client->getStatus() == RpcClient::Status::Healthy) {
            new_healthy_clients.push_back(client);
        }
    }
    
    std::unique_lock lock(mutex_);
    healthy_clients_.swap(new_healthy_clients);
}

std::shared_ptr<RpcClient> RpcClientPool::get() {
    std::shared_lock lock(mutex_);
    
    if (!healthy_clients_.empty()) {
        size_t idx = next_idx_.fetch_add(1, std::memory_order_relaxed) 
                     % healthy_clients_.size();
        return healthy_clients_[idx];
    }
    
    return nullptr;
}

std::vector<std::shared_ptr<RpcClient>> RpcClientPool::getAllClients() const {
    return all_clients_;
}
