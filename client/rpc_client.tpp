// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __CLIENT_RPC_TPP__
#define __CLIENT_RPC_TPP__

namespace dandelion {

template<typename REQ, ProtocolType PROTO_TYPE>
bool RpcClient::serialize(const REQ& req, std::string& out) {
    if constexpr (PROTO_TYPE == ProtocolType::ProtoBuf) {
        return req.SerializeToString(&out);
    } else if constexpr (PROTO_TYPE == ProtocolType::BinaryStruct) {
        cc::Payload payload;
        req.serialize(payload);
        out = payload.getData();
        return true;
    }
    return false;
}

template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
RpcResult RpcClient::coSyncCall(const REQ& req,
                                std::shared_ptr<RSP>& rsp, 
                                uint32_t timeout) {
    auto worker = worker_.lock();
    if (!worker) {
        return RpcResult(RpcErrorCode::WorkerIsNull, "worker is null");
    }

    auto scheduler = worker->getScheduler();
    if (!scheduler) {
        return RpcResult(RpcErrorCode::SchedulerIsNull, "scheduler is null");
    }

    auto controller = worker->getRpcController();
    if (!controller) {
        return RpcResult(RpcErrorCode::RpcControllerIsNull, 
            "RpcController is null");
    }

    uint64_t request_id = generateRequestId();
    controller->reset();
    controller->setScheduler(scheduler);
    controller->setRequestId(request_id);
    
    auto timer_task = common_option_.timer->schedule(timeout, 
        [controller]() {
            if (controller) {
                controller->coSetTimeout();
            }
        });

    if (!timer_task) {
        return RpcResult(RpcErrorCode::TimerTaskIsNull, "timer task is null");
    }

    worker->registerPendingCallback<REQ, RSP, PROTO_TYPE>(request_id, 
        [controller](const std::shared_ptr<RSP>& msg) {
            if (controller) {
                auto result = std::dynamic_pointer_cast<RSP>(msg);
                controller->coSetResult<RSP>(result);
            }
    });
    
    std::string message;
    if (!serialize<REQ, PROTO_TYPE>(req, message)) {
        worker->unregisterPendingCallback<PROTO_TYPE>(request_id);
        common_option_.timer->cancel(timer_task);
        return RpcResult(RpcErrorCode::SerializeFailed, "Serialize failed");
    }

    if (!Codec::sendMessage(conn_.get(), static_cast<uint32_t>(PROTO_TYPE),
                            REQ::URI, request_id, message)) {
        worker->unregisterPendingCallback<PROTO_TYPE>(request_id);
        common_option_.timer->cancel(timer_task);
        return RpcResult(RpcErrorCode::SendFailed, "Send message failed");
    }

    rsp = controller->coWaitResult<RSP>();
    if (!rsp) {
        return RpcResult(RpcErrorCode::Timeout, "Request timeout");
    }

    common_option_.timer->cancel(timer_task);
    return RpcResult(RpcErrorCode::Success, "Success");
}

template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
RpcResult RpcClient::asyncCall(const REQ& req,
        uint32_t timeout,
        std::function<void(const std::shared_ptr<RSP>&)> callback) {
    auto completed = std::make_shared<std::atomic<bool>>(false);

    auto worker = worker_.lock();
    if (!worker) {
        return RpcResult(RpcErrorCode::WorkerIsNull, "worker is null");;
    }

    auto timer_task = common_option_.timer->schedule(timeout, 
        [completed, callback]() {
            if (!completed->exchange(true)) {
                callback(nullptr);
            }
        });

    if (!timer_task) {
        return RpcResult(RpcErrorCode::TimerTaskIsNull, "timer task is null");
    }

    uint64_t request_id = generateRequestId();

    worker->registerPendingCallback<REQ, RSP, PROTO_TYPE>(request_id, 
        [completed, callback, timer_task, timer = common_option_.timer](
                const std::shared_ptr<RSP>& msg) {
            if (!completed->exchange(true)) {
                timer->cancel(timer_task);
                callback(msg);
            }
    });
    
    std::string message;
    if (!serialize<REQ, PROTO_TYPE>(req, message)) {
        worker->unregisterPendingCallback<PROTO_TYPE>(request_id);
        common_option_.timer->cancel(timer_task);
        return RpcResult(RpcErrorCode::SerializeFailed, "Serialize failed");
    }

    if (!Codec::sendMessage(conn_.get(), static_cast<uint32_t>(PROTO_TYPE),
                            REQ::URI, request_id, message)) {
        worker->unregisterPendingCallback<PROTO_TYPE>(request_id);
        common_option_.timer->cancel(timer_task);
        return RpcResult(RpcErrorCode::SendFailed, "Send message failed");
    }

    return RpcResult(RpcErrorCode::Success, "Success");
}

/*
template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
std::future<std::shared_ptr<RSP>> RpcClient::asyncCall(const REQ& req,
                                                       uint32_t timeout) {
    auto promise = std::make_shared<std::promise<std::shared_ptr<RSP>>>();
    auto completed = std::make_shared<std::atomic<bool>>(false);

    auto worker = worker_.lock();
    if (!worker) {
        promise->set_exception(std::make_exception_ptr(
            std::logic_error("worker is null")));
        return promise->get_future();
    }

    auto timer_task = common_option_.timer->schedule(timeout, 
        [promise, completed]() {
            if (!completed->exchange(true)) {
                promise->set_exception(std::make_exception_ptr(
                    std::runtime_error("timeout")));
            }
        });

    if (!timer_task) {
        promise->set_exception(std::make_exception_ptr(
            std::logic_error("timer_task is null")));
        return promise->get_future();
    }

    uint64_t request_id = generateRequestId();

    worker->registerPendingCallback<REQ, RSP, PROTO_TYPE>(request_id, 
        [promise, completed, timer_task, timer = common_option_.timer](
                const std::shared_ptr<RSP>& msg) {
            timer->cancel(timer_task);
            if (!completed->exchange(true)) {
                promise->set_value(msg);
            }
    });
    
    std::string message;
    if (!serialize<REQ, PROTO_TYPE>(req, message)) {
        worker->unregisterPendingCallback<PROTO_TYPE>(request_id);
        common_option_.timer->cancel(timer_task);
        if (!completed->exchange(true)) {
            promise->set_exception(std::make_exception_ptr(
                std::logic_error("serialize failed")));
        }
        return promise->get_future();
    }

    if (!Codec::sendMessage(conn_.get(), static_cast<uint32_t>(PROTO_TYPE),
                            REQ::URI, request_id, message)) {
        worker->unregisterPendingCallback<PROTO_TYPE>(request_id);
        common_option_.timer->cancel(timer_task);
        if (!completed->exchange(true)) {
            promise->set_exception(std::make_exception_ptr(
                std::logic_error("sendMessage failed")));
        }
        return promise->get_future();
    }

    return promise->get_future();
}
*/

} // namespace dandelion

#endif // __CLIENT_RPC_TPP__