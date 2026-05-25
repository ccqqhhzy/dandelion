// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __DISPATCHER_PB_H__
#define __DISPATCHER_PB_H__

#include <memory>
#include <google/protobuf/message.h>
#include "dispatcher_base/dispatcher_base.h"


namespace dandelion {
namespace pb {


using MessagePtr = std::shared_ptr<google::protobuf::Message>;

class Dispatcher 
    : public detail::GenericDispatcher<detail::PbProtocol, Dispatcher> {
public:

    MessagePtr createMessage(uint32_t protocol_uri) override;

    template <typename T>
    DescriptorPtr getDescriptor() {
        static auto desc = T::descriptor();
        return desc;
    }
};

} // namespace pb
} // namespace dandelion
#endif //  __DISPATCHER_PB_H__