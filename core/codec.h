// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __CODEC_H__
#define __CODEC_H__

#include <stdint.h>
#include <string>
#include <poll.h>
#include <unordered_map>

#include "protocol.h"
#include "connection.h"
#include "dispatcher_pb/protocol_pb.h"
#include "dispatcher_cc/protocol_cc.h"


namespace dandelion {

class Codec {
public:
    explicit Codec();
    virtual ~Codec() {}

    bool processMessage(Connection* conn);

    static bool sendMessage(Connection* conn, 
                            uint32_t protocol_type,
                            uint32_t protocol_uri, 
                            uint64_t request_id,
                            const std::string& message);

    std::shared_ptr<Protocol> getProtocol(ProtocolType protocol_type);

private:
    int unpack(Connection* conn, 
               ProtocolHead& head, 
               char** data, 
               uint32_t& len);

    static bool pack(Connection* conn, 
                     uint32_t protocol_type, 
                     uint32_t protocol_uri,
                     uint64_t request_id, 
                     const std::string& message);

    std::unordered_map<ProtocolType, std::shared_ptr<Protocol>> protocol_map_;
};

} //namespace dandelion

#endif // __CODEC_H__ 