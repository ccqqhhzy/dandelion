// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __DISPATCHER_BASE_H__
#define __DISPATCHER_BASE_H__

#include <string>
#include <unordered_map>
#include <functional>
#include <memory>
#include <mutex>
#include <array>

#include "protocol_traits.h"
#include "callback.h"
#include "common/log.h"


namespace dandelion {
namespace detail {

template<typename PROTOCOL, typename DISPATCHER>
class GenericDispatcher {
public:
    using Traits = detail::ProtocolTraits<PROTOCOL>;
    using MessageType = typename Traits::MessageType;
    using DescriptorPtr = typename Traits::DescriptorPtr;
    using MessagePtr = std::shared_ptr<MessageType>;
    using CallbackPtr = std::shared_ptr<ICallback>;
    using PendingCallback = std::function<void(const MessagePtr&)>;

    using DescriptorMap = std::unordered_map<uint32_t, DescriptorPtr>;
    using CallbackMap = std::unordered_map<uint32_t, CallbackPtr>;
    using Req2RspMap = std::unordered_map<uint32_t, uint32_t>;
    using PendingCallbackMap = std::unordered_map<uint64_t, PendingCallback>;

    virtual ~GenericDispatcher() = default;

   template<typename REQ, typename RSP>
    void registerCallback(std::function<void(const std::shared_ptr<REQ>&,
                                const std::shared_ptr<RSP>&)> callback) {
        auto cb = std::make_shared<Callback<PROTOCOL, REQ, RSP>>();
        cb->setServerRequest(callback);
        callback_[REQ::URI] = cb;
        req2rsp_[REQ::URI] = RSP::URI;
        descriptor_[REQ::URI] = static_cast<DISPATCHER*>(this)
            ->template getDescriptor<REQ>();
        descriptor_[RSP::URI] = static_cast<DISPATCHER*>(this)
            ->template getDescriptor<RSP>();

        assert(REQ::URI - RSP::URI != 0);
        LOG_INFO("{} registerCallback! req uri:{}, rsp uri:{}", Traits::name(),
            static_cast<uint32_t>(REQ::URI), static_cast<uint32_t>(RSP::URI));
    }

    template<typename REQ, typename RSP>
    void registerPendingCallback(uint64_t request_id,
            std::function<void(const std::shared_ptr<RSP>&)> callback) {
        req2rsp_[RSP::URI] = RSP::URI;
        
        if (!existProtocolUri(RSP::URI)) {
            descriptor_[RSP::URI] = static_cast<DISPATCHER*>(this)
                ->template getDescriptor<RSP>();
        }

        size_t shard_index = getShardIndex(request_id);
        auto& shard = callback_shard_[shard_index];

        std::lock_guard<std::mutex> lock(shard.mutex);
        shard.callback[request_id] = [callback](const MessagePtr& msg) {
            auto rsp = std::static_pointer_cast<RSP>(msg);
            callback(rsp);
        };
    }

    template<typename T>
    void registerDescriptor()
    {
        if (!existProtocolUri(T::URI)) {
            descriptor_[T::URI] = static_cast<DISPATCHER*>(this)
                ->template getDescriptor<T>();
        }
    }

    bool onServerRequest(uint32_t req_uri, const MessagePtr& req, 
                         const VoidPtr& rsp) {
        auto it = callback_.find(req_uri);
        if (it != callback_.end()) {
            it->second->onServerRequest(req, rsp);
            return true;
        }
        LOG_ERROR("no callback! req_uri:{}", req_uri);
        return false;
    }

    bool onPendingResponse(uint64_t request_id, const MessagePtr& rsp) {
        size_t shard_index = getShardIndex(request_id);
        auto& shard = callback_shard_[shard_index];

        PendingCallback callback;
        {
            std::lock_guard<std::mutex> lock(shard.mutex);
            auto it = shard.callback.find(request_id);
            if (it != shard.callback.end()) {
                callback = std::move(it->second);
                shard.callback.erase(it);
            }
        }

        if (callback) {
            callback(rsp);
            return true;
        }
        return false;
    }

    void unregisterPendingCallback(uint64_t request_id) {
        size_t shard_index = getShardIndex(request_id);
        auto& shard = callback_shard_[shard_index];

        std::lock_guard<std::mutex> lock(shard.mutex);
        shard.callback.erase(request_id);
    }

    bool existProtocolUri(uint32_t protocolUri) const {
        return descriptor_.find(protocolUri) != descriptor_.end();
    }

    uint32_t getRspUri(uint32_t req_uri) const {
        auto it = req2rsp_.find(req_uri);
        return it != req2rsp_.end() ? it->second : 0;
    }

    virtual MessagePtr createMessage(uint32_t protocolUri) = 0;


    template <typename T>
    DescriptorPtr getDescriptor();

protected:
    size_t getShardIndex(uint64_t request_id) const {
        return request_id % kNumShards;
    }

    CallbackMap callback_;
    Req2RspMap req2rsp_;

    // Use to create MessagePtr base on Descriptor.
    DescriptorMap descriptor_;

    // 分片减少竞争
    static const size_t kNumShards = 256;
    struct CallbackShard {
        // 一次性回调，key:request_id
        PendingCallbackMap callback;
        mutable std::mutex mutex;
    };
    std::array<CallbackShard, kNumShards> callback_shard_;
};

} // namespace detail
} // namespace dandelion
#endif //  __DISPATCHER_BASE_H__