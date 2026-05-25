// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __DISPATCHER_TRAITS_H__
#define __DISPATCHER_TRAITS_H__

#include <memory>
//#include <google/protobuf/message.h>
//#include <google/protobuf/descriptor.h>
//#include "dispatcher_cc/serialize.h"

#include "dispatcher_pb/dispatcher.h"
#include "dispatcher_cc/dispatcher.h"
#include "core/protocol.h"


namespace dandelion {

template<ProtocolType PROTO_TYPE>
struct DispatcherTrait;

template<>
struct DispatcherTrait<ProtocolType::ProtoBuf> {
    using DispatcherType = pb::Dispatcher;
};

template<>
struct DispatcherTrait<ProtocolType::BinaryStruct> {
    using DispatcherType = cc::Dispatcher;
};


} // namespace dandelion

#endif // __DISPATCHER_TRAITS_H__