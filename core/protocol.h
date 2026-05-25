// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __PROTOCOL_H__
#define __PROTOCOL_H__

#include <stdint.h>
#include <string.h>
#include <arpa/inet.h>
#include <memory>

#include "common/endian_swap.h"
#include "connection.h"
#include "errorcode.h"

/*
#define OFFSETOF(type, member) \
    ((size_t)(((type*)0)->member))
*/


namespace dandelion {

enum class ProtocolType : uint32_t {
    ProtoBuf = 1,     // google protobuf
    BinaryStruct = 2, // self-define struct: binary serialize/unserialize
};

enum class MsgLengthStatus : uint32_t{
    Ok = 0,
    Error = 1,
    NotComplete = 2,
};

static constexpr size_t kExtendSize = 8;

struct ProtocolHead {
    uint32_t length;        // message length, head + body len
    uint8_t  protocol_type; // enum ProtocolType
    uint32_t protocol_uri;  // unique identify of biz protocol
    uint64_t request_id;    // unique id in the process, used for multiplexing
    uint32_t checksum;      // checksum of payload
    uint64_t trace_id;
    char extend[kExtendSize]; // reserve space

    ProtocolHead() 
        : length(0),
          protocol_type(static_cast<uint8_t>(ProtocolType::ProtoBuf)),
          protocol_uri(0),
          request_id(0),
          checksum(0),
          trace_id(0) {
        memset(extend, 0, kExtendSize);
    }

    inline static uint32_t getLen() { return sizeof(ProtocolHead); }

    inline bool unpack(const char* buff, uint32_t len) {
        if(nullptr == buff || len < getLen()) {
            return false;
        }    

        const char* position = buff;

        length = ntohl(*(const uint32_t*)position);
        position += sizeof(length);
    
        protocol_type = *(const uint8_t*)position;
        position += sizeof(protocol_type);
    
        protocol_uri = ntohl(*(const uint32_t*)position);
        position += sizeof(protocol_uri);
    
        request_id = XNTOH64(*(const uint64_t*)position);
        position += sizeof(request_id);

        checksum = ntohl(*(const uint32_t*)position);
        position += sizeof(checksum);

        trace_id = XNTOH64(*(const uint64_t*)position);
        position += sizeof(trace_id);

        memcpy(extend, position, kExtendSize);

        return true;
    }

    inline bool pack(char* buff, uint32_t len) {
        if (nullptr == buff || len < getLen()) {
            return false;
        }

        char *position = buff;
        *(uint32_t*)position = htonl(length);
        position += sizeof(length);

        *(uint8_t*)position = protocol_type;
        position += sizeof(protocol_type);

        *(uint32_t*)position = htonl(protocol_uri);
        position += sizeof(protocol_uri); 

        *(uint64_t*)position = XHTON64(request_id);
        position += sizeof(request_id);

        *(uint32_t*)position = htonl(checksum);
        position += sizeof(checksum);

        *(uint64_t*)position = XHTON64(trace_id);
        position += sizeof(trace_id);

        memcpy(position, extend, kExtendSize);    

        return true;
    }

    static MsgLengthStatus getPackageSize(char* buff, uint32_t len, 
                                          uint32_t& package_size) {
        if (len <= sizeof(ProtocolHead)) {
            return MsgLengthStatus::NotComplete;
        }
 
        uint32_t msg_len = ntohl(((ProtocolHead*)buff)->length);
        if (msg_len < sizeof(ProtocolHead)) {
            return MsgLengthStatus::Error;
        }

        if (msg_len > len) {
            return MsgLengthStatus::NotComplete;
        }

        package_size = msg_len;
        
        return MsgLengthStatus::Ok;
    }
};

using VoidPtr = std::shared_ptr<void>;

class Protocol {
public:
    virtual ~Protocol() = default;
    
    virtual bool parseToMessage(const char* package, uint32_t package_size, 
                                uint32_t protocol_uri, VoidPtr& message) = 0;

    virtual bool serializeToString(VoidPtr& message, std::string& data) = 0;

    virtual bool dispatch(const char* package, uint32_t package_size, 
        uint32_t protocol_uri, uint64_t request_id, Connection* conn) = 0;

    virtual VoidPtr getDispatcher() = 0;
};

} // namespace dandelion
#endif // __PROTOCOL_H__