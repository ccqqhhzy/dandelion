// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <string.h>
#include <thread>
#include <chrono>

#include "codec.h"
#include "errorcode.h"
#include "common/crc32c.h"
#include "common/log.h"


using namespace dandelion;
using namespace dandelion::cc;
using namespace dandelion::pb;

Codec::Codec() {
    protocol_map_[ProtocolType::ProtoBuf] = std::make_shared<PbProtocol>();
    protocol_map_[ProtocolType::BinaryStruct] = std::make_shared<CcProtocol>();
}

bool Codec::processMessage(Connection* conn) {
    while (true) {
        ProtocolHead head;
        char* package = nullptr;
        uint32_t package_size = 0;

        int ret = unpack(conn, head, &package, package_size);
        if (0 == ret) {
            return true;
        } else if (ret < 0) {
            return false;
        }

        ProtocolType protocol_type = static_cast<ProtocolType>(
            head.protocol_type);

        if (protocol_map_.find(protocol_type) == protocol_map_.end()) {
            LOG_ERROR("unknown protocol, ip,port: {},{} type:{},fd:{}",
                conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port,
                head.protocol_type, conn->getFd());
            return false;
        }
      
        if (!protocol_map_[protocol_type]->dispatch(package, package_size,
                head.protocol_uri, head.request_id, conn)) {
            return false;
        }
    }
    
    return true;
}

int Codec::unpack(Connection* conn, ProtocolHead& head, char** data, 
                  uint32_t& len) {
    Buffer* rcvbuf = conn->getRcvBuf();
    assert(rcvbuf);

    uint32_t data_size = rcvbuf->size();
    if (0 == data_size) {
        return 0;
    }

    char* package = rcvbuf->getReadPtr();
    assert(package);
    uint32_t package_size = 0;
    MsgLengthStatus status = ProtocolHead::getPackageSize(package, 
            data_size, package_size);

    if (MsgLengthStatus::Ok == status) {
        // do nothing
        // get package len
    } else if (MsgLengthStatus::NotComplete == status) {
        return 0;
    } else if (MsgLengthStatus::Error == status) {
        LOG_ERROR("getPackageSize failed, remote ip,port: {},{}", 
            conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
        return -1;
    }
    
    head.unpack(package, package_size);
    rcvbuf->setReadSize(package_size);

    *data = package;
    len = package_size;

    if (head.checksum > 0) {
        uint32_t head_len = ProtocolHead::getLen();
        const char* payload = package + head_len;
        uint32_t payload_len = package_size - head_len;

        uint32_t checksum = crc32c::Value(payload, payload_len);

        if (head.checksum != checksum) {
            LOG_ERROR("checksum failed, remote ip:{},port:{}, checksum:{},{}",
                conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port,
                head.checksum, checksum);
            return -1;
        }
    }

    return package_size;
}

bool Codec::sendMessage(Connection* conn, 
                        uint32_t protocol_type, 
                        uint32_t protocol_uri, 
                        uint64_t request_id,
                        const std::string& message) {
    // retry pack (pack return false only when buffer is not enough)
    static const int MAX_RETRIES = 3;
    for (int i = 0; i < MAX_RETRIES; ++i) { 
        if (pack(conn, protocol_type, protocol_uri, request_id, message)) {
            return conn->tcpSend();
        }

        if (i < MAX_RETRIES - 1) {
            conn->tcpSend();
        }

        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return false;
}

bool Codec::pack(Connection* conn,
                 uint32_t protocol_type,
                 uint32_t protocol_uri,
                 uint64_t request_id,
                 const std::string& message) {
    const char* payload = message.c_str();
    uint32_t payload_len = message.length();
    uint32_t head_len = ProtocolHead::getLen();
    
    ProtocolHead head;
    head.length = head_len + payload_len;
    head.protocol_type = protocol_type;
    head.protocol_uri = protocol_uri;
    head.request_id = request_id;

    if (conn->getEnableChecksum()) {
        head.checksum = crc32c::Value(payload, payload_len);
    }

    char* start = conn->getSndBuf()->appendAt(head_len);
    if (!start) {
        LOG_ERROR("appendAt failed, buff reached maximum capacity,"
            "protocol_uri:{},request_id:{}", protocol_uri, request_id);
        return false;
    }

    if (!head.pack(start, head_len)) {
        LOG_ERROR("pack failed! protocol_uri:{},request_id:{}",
            protocol_uri, request_id);
        return false;
    }

    if (!conn->intoSndBuf(payload, payload_len)) {
        LOG_ERROR("intoSndBuf failed! protocol_uri:{},request_id:{}",
            protocol_uri, request_id);
        return false;
    }
    
    return true;
}

std::shared_ptr<Protocol> Codec::getProtocol(ProtocolType protocol_type) {
    if (protocol_map_.find(protocol_type) == protocol_map_.end()) {
        return nullptr;
    }
    return protocol_map_[protocol_type];
}