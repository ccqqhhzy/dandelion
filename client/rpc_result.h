// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __RPC_RESULT_H__
#define __RPC_RESULT_H__

#include <string>

namespace dandelion {

enum class RpcErrorCode {
    Success = 0,
    SerializeFailed,
    SendFailed,
    Timeout,
    WorkerIsNull,
    SchedulerIsNull,
    RpcControllerIsNull,
    TimerTaskIsNull,
};

struct RpcResult {
    RpcErrorCode error_code;
    std::string error_message;
    
    RpcResult(RpcErrorCode code, const std::string& msg) 
        : error_code(code), error_message(msg) {}
    
    bool isOk() const {
        return error_code == RpcErrorCode::Success; 
    }

    bool isTimeout() const { 
        return error_code == RpcErrorCode::Timeout; 
    }
};

} // namespace dandelion
#endif // __RPC_RESULT_H__