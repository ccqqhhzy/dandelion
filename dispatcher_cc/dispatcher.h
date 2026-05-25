// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __DISPATCHER_CC_H__
#define __DISPATCHER_CC_H__

#include <memory>

#include "dispatcher_base/dispatcher_base.h"

namespace dandelion {
namespace cc {


using MessagePtr = std::shared_ptr<RpcMessage>;

class Dispatcher : public detail::GenericDispatcher<detail::CcProtocol, Dispatcher> {
public:
    
    MessagePtr createMessage(uint32_t protocol_uri) override;

    template <typename T>
    DescriptorPtr getDescriptor() {
        static auto desc = std::make_shared<T>();
        return desc;
    }
};

} // namespace cc
} // namespace dandelion
#endif // __DISPATCHER_CC_H__