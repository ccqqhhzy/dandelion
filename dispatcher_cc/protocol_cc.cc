// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include "protocol_cc.h"
#include "core/codec.h"
#include "core/rate_limiter.h"
#include "core/worker.h"
#include "common/log.h"

using namespace dandelion;
using namespace cc;

CcProtocol::CcProtocol()
    : dispatcher_(new Dispatcher()) {
}

bool CcProtocol::parseToMessage(const char* package, uint32_t package_size,
                                uint32_t protocol_uri, VoidPtr& message) {
    MessagePtr mes = dispatcher_->createMessage(protocol_uri);
    if (!mes) {
        return false;
    }

    uint32_t head_len = ProtocolHead::getLen();
    const char* data = package + head_len;
    int len = package_size - head_len;
    Payload payload(const_cast<char*>(data), len);
    mes->unserialize(payload);
    message = mes;
    
    return true;
}

bool CcProtocol::serializeToString(VoidPtr& message, std::string& data) {
    MessagePtr mes = std::static_pointer_cast<RpcMessage>(message);
    Payload payload;
    mes->serialize(payload);
    data = payload.getData();
    return true;
}

bool CcProtocol::dispatch(const char* package, uint32_t package_size, 
        uint32_t protocol_uri, uint64_t request_id, Connection* conn) {
    VoidPtr voidMessage;
    if (!parseToMessage(package, package_size, protocol_uri, voidMessage)) {
        return false;
    }
    MessagePtr mes = std::static_pointer_cast<RpcMessage>(voidMessage);
    
    uint32_t rsp_uri = dispatcher_->getRspUri(protocol_uri);
    if (0 == rsp_uri) {
        LOG_ERROR("getRspUri ret 0! protocol_uri:{}", protocol_uri);
        return false;
    }

    if (protocol_uri != rsp_uri) {
        // Server-side request callback
        // Create response message
        MessagePtr rsp = dispatcher_->createMessage(rsp_uri);
        if (!rsp) {
            LOG_ERROR("createMessage ret null! protocol_uri:{},rsp_uri:{}", 
                protocol_uri, rsp_uri);
            return false;
        }

        // Check rate limit
        if (!RateLimiter::getInstance().allow()) {
            LOG_INFO("rateLimit remote ip:{},port:{},uri:{},fd:{}",
                conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port,
                protocol_uri, conn->getFd());
            
            return sendErrorResponse(conn, rsp, rsp_uri, request_id, 
                ErrorCode::RateLimited, "system busy!");
        }

        // Handle request in coroutine
        Worker::current()->enqueueRequestTask([&, this, protocol_uri, 
                mes, rsp, conn, request_id, rsp_uri]() {
            if (!dispatcher_->onServerRequest(protocol_uri, mes, rsp)) {
                LOG_ERROR("onServerRequest fail, protocol_uri:{},rsp_uri:{}", 
                    protocol_uri, rsp_uri);
                return;
            }

            // This coroutine maybe yield in onServerRequest(), 
            // tcp connection maybe reset by client at this duration.
            if (conn->getStatus() != ConnStatus::Ok) {
                LOG_INFO("connect broken, remote ip:{},port:{},uri:{},fd:{}",
                    conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port,
                    protocol_uri, conn->getFd());
                return;
            }

            cc::Payload payload;
            rsp->serialize(payload);

            uint32_t protocol_type = static_cast<uint32_t>(
                ProtocolType::BinaryStruct);

            if (!Codec::sendMessage(conn, protocol_type, rsp_uri, 
                                    request_id, payload.getData())) {
                LOG_ERROR("sendMessage fail, protocol_uri:{},rsp_uri:{},"
                    "request_id:{}", protocol_uri, rsp_uri, request_id);
                return;
            }
        });
    } else {
        // Client-side response callback
        if (!dispatcher_->onPendingResponse(request_id, mes)) {
            LOG_WARN("onPendingResponse fail, expired or duplicate,"
                "protocol_uri:{},request_id:{}", protocol_uri, request_id);
            // Just ignore, note: if return false, the fd will be closed
            return true;
        }
    }

    return true;
}

bool CcProtocol::sendErrorResponse(Connection* conn,
                                   MessagePtr rsp,
                                   uint32_t rsp_uri, 
                                   uint64_t request_id,
                                   ErrorCode error_code, 
                                   const std::string& error_msg) {
    // 要求协议包含 error_code 和 error_msg 字段
    rsp->setErrorCode(static_cast<uint32_t>(error_code));
    rsp->setErrorMsg(error_msg);

    cc::Payload payload;
    rsp->serialize(payload);

    return Codec::sendMessage(conn, 
        static_cast<uint32_t>(ProtocolType::BinaryStruct), 
        rsp_uri, request_id, payload.getData());
}

VoidPtr CcProtocol::getDispatcher() {
    return dispatcher_;
}