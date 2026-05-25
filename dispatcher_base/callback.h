// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __CALLBACK_H__
#define __CALLBACK_H__

#include <memory>
#include <functional>

#include "protocol_traits.h"
#include "callback_base.h"


namespace dandelion {
namespace detail {


template<typename Protocol, typename REQ, typename RSP>
class Callback : public ICallback {
public:
    using Traits = detail::ProtocolTraits<Protocol>;
    using MessageType = typename Traits::MessageType;
    using MessagePtr = std::shared_ptr<MessageType>;

    using ServerRequest = std::function<void (const std::shared_ptr<REQ>&,
        const std::shared_ptr<RSP>&)>;

    using AsyncCallback = std::function<void (const std::shared_ptr<RSP>&)>;

    explicit Callback() = default;

    void setServerRequest(const std::function<void (
            const std::shared_ptr<REQ>&,const std::shared_ptr<RSP>&)> cb) {
        callback_ = cb;
    }

    void setAsyncCallback(const std::function<void (
                                const std::shared_ptr<RSP>&)>& cb) {
        async_callback_ = cb;
    }

    void onServerRequest(const VoidPtr& req, const VoidPtr& rsp) const {
        auto concrete_req = down_pointer_cast<REQ>(req);
        auto concrete_rsp = down_pointer_cast<RSP>(rsp);
        assert(concrete_req && concrete_rsp);
        callback_(concrete_req, concrete_rsp);
    }

    void onAsyncResponse(const VoidPtr& rsp) const {
        auto concrete_rsp = down_pointer_cast<RSP>(rsp);
        assert(concrete_rsp);
        async_callback_(concrete_rsp);
    }

private:
    ServerRequest callback_;
    AsyncCallback async_callback_;
};

} // namespace detail
} // namespace dandelion

#endif // __CALLBACK_H__