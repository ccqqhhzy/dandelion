// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __PROTOCOL_CC_H__
#define __PROTOCOL_CC_H__

#include <cassert>
#include <functional>

#include "serialize.h"
#include "dispatcher.h"
#include "core/protocol.h"
#include "dispatcher_base/protocol_traits.h"


namespace dandelion {
namespace cc {

class CcProtocol : public Protocol {
public:
    using MessagePtr = std::shared_ptr<RpcMessage>;

    CcProtocol();
    virtual ~CcProtocol() = default;
    
    virtual bool parseToMessage(const char* data, 
                                uint32_t len, 
                                uint32_t protocol_uri, 
                                VoidPtr& message) override;

    virtual bool serializeToString(VoidPtr& message, 
                                   std::string& data) override;

    virtual bool dispatch(const char* data, 
                          uint32_t len, 
                          uint32_t protocol_uri, 
                          uint64_t request_id, 
                          Connection* conn) override;

    virtual VoidPtr getDispatcher() override;

private:
    bool sendErrorResponse(Connection* conn,
                           MessagePtr rsp,
                           uint32_t rsp_uri, 
                           uint64_t request_id,
                           ErrorCode error_code, 
                           const std::string& error_msg);

    std::shared_ptr<Dispatcher> dispatcher_;
};

} // namespace tiynrpc
} // cc
#endif // __PROTOCOL_CC_H__