// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __PROTOCOL_TRAITS_H__
#define __PROTOCOL_TRAITS_H__

#include <memory>
#include <google/protobuf/message.h>
#include <google/protobuf/descriptor.h>
#include "dispatcher_cc/serialize.h"

//#include "dispatcher_pb/dispatcher.h"
//#include "dispatcher_cc/dispatcher.h"
#include "core/protocol.h"


namespace dandelion {
namespace detail {

// 协议标签
struct PbProtocol {};
struct CcProtocol {};

// 协议元信息 traits
template<typename ProtocolTag>
struct ProtocolTraits;

// pb 协议 traits
template<>
struct ProtocolTraits<PbProtocol> {
    using MessageType = google::protobuf::Message;
    using DescriptorPtr = const google::protobuf::Descriptor*;
    static const char* name() { return "pb"; }

    static constexpr auto protocol_type = ProtocolType::ProtoBuf;
};

// cc 协议 traits
template<>
struct ProtocolTraits<CcProtocol> {
    using MessageType = cc::RpcMessage;
    using DescriptorPtr = std::shared_ptr<cc::RpcMessage>;
    static const char* name() { return "cc"; }

    static constexpr auto protocol_type = ProtocolType::BinaryStruct;
};

using VoidPtr = std::shared_ptr<void>;

} // namespace detail
} // namespace dandelion

#endif // __PROTOCOL_TRAITS_H__