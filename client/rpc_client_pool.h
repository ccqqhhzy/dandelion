// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __RPC_CLIENT_POOL__
#define __RPC_CLIENT_POOL__

#include <vector>
#include <memory>
#include <shared_mutex>
#include <mutex>
#include <atomic>


namespace dandelion {

class RpcClient;

class RpcClientPool {    
public:
    RpcClientPool() = default;

    void push(std::shared_ptr<RpcClient> client);

    void updateHealthyClients();

    std::shared_ptr<RpcClient> get();

    std::vector<std::shared_ptr<RpcClient>> getAllClients() const;
    
private:
    std::vector<std::shared_ptr<RpcClient>> all_clients_;

    std::vector<std::shared_ptr<RpcClient>> healthy_clients_;
    mutable std::shared_mutex mutex_;

    std::atomic<size_t> next_idx_{0};
};

} // namespace dandelion
#endif // __RPC_CLIENT_POOL__