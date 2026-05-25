// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

// file: dispatcher_pb/dispatcher.cpp

#include <google/protobuf/descriptor.h>
#include "dispatcher.h"


using namespace dandelion;
using namespace pb;

MessagePtr Dispatcher::createMessage(uint32_t protocol_uri) {
    // create obj base on Descriptor
    auto it = descriptor_.find(protocol_uri);
    if (it == descriptor_.end()) {
        LOG_ERROR("no DescriptorPtr! protocol_uri:{}", protocol_uri);
        return nullptr;
    }

    const google::protobuf::Descriptor* descriptor = it->second;
    if (descriptor) {
        const google::protobuf::Message* prototype =
          google::protobuf::MessageFactory::generated_factory()->
                GetPrototype(descriptor);
        if (prototype) {
            google::protobuf::Message* message = prototype->New();
            MessagePtr mes(message);
            return mes;
        }
    } else {
        LOG_ERROR("getDescriptor failed! protocol_uri:{}", protocol_uri);
    }
 
    return nullptr;
}