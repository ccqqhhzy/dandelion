// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __WORKER_H__
#define __WORKER_H__ 

#include <vector>
#include <unordered_map>
#include <thread>
#include <atomic>

#include "codec.h"
#include "poller.h"
#include "option.h"
#include "common/log.h"
#include "common/resource_pool.h"
#include "common/stoppable.h"
#include "common/concurrentqueue.h"
#include "coroutine/scheduler.h"
#include "dispatcher_base/dispatcher_traits.h"
#include "client/rpc_client_pool.h"
#include "client/rpc_controller.h"


namespace dandelion {
class RpcClient;

using PrepareProtobufCallback = std::function<void()>;

class Worker 
    : public Stoppable, 
      // RpcClient binds with worker, and rpc call will use rpc controller
      // that will be catched by timer to set timeout(timer thread)
      public std::enable_shared_from_this<Worker> {
public:
    explicit Worker(const ServerOption& opt);
    virtual ~Worker();

    size_t getConnNum() const {
        return conn_num_.load();
    }
    pid_t getTid() const {
        return tid_.load();
    }
    size_t getPendingTaskQueueSize() const {
        return pending_task_queue_.size_approx();
    }

    virtual void run(void) override;
    void start();

    // notify from watcher thread
    void notifyNewConnection(const NewConnectionInfo& new_conn);

    // request task enqueued by dispatcher in current worker thread
    void enqueueRequestTask(std::function<void()> task);

    void enqueueInLoop(std::function<void()> task);

    static Worker* current();
    static void setCurrent(Worker* worker);
    std::shared_ptr<Scheduler> getScheduler() { return scheduler_; }
    std::shared_ptr<Poller> getPoller() { return poller_; }
    std::shared_ptr<Codec> getCodec() { return codec_; }
    void setPrepareProtobufCallback(PrepareProtobufCallback callback) {
        prepare_protobuf_callback_ = std::move(callback);
    }

    std::shared_ptr<RpcController> getRpcController() {
        return rpc_controller_pool_->get();
    }   

    void onRead(int fd, int events, const std::shared_ptr<Connection>& conn);

    // server-side
    template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
    bool registerCallback(std::function<void(const std::shared_ptr<REQ>&,
        const std::shared_ptr<RSP>&)> callback);

    // client-side
    template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
    bool registerPendingCallback(uint64_t request_id,
        const std::function<void(const std::shared_ptr<RSP>&)>& callback);

    template<ProtocolType PROTO_TYPE>
    void unregisterPendingCallback(uint64_t request_id);

    std::shared_ptr<RpcClient> getRpcClient(const std::string& service_name);

    bool isInLoopThread() const;

private:
    bool prepare();

    void initializeProtobufEnv();

    void createKeepAliveTaskCoroutines();
    void coProcessKeepAliveTasks();

    void createPendingTaskCoroutines();
    void coProcessPendingTasks();

    void acceptNewConnection(const NewConnectionInfo& new_conn);
    void processNewConnection();

    void resumeCoroutines();
    
    auto clearConnAndEraseFromConnMap(const std::shared_ptr<Connection>& conn);
    void doRecycle();

    void onReadWakeUpFd();
    void onWrite(int fd, int events, const std::shared_ptr<Connection>& conn);
    void checkIdleConnections(int fd, int events, void* arg);
    void keepAliveRpcClients(int fd, int events, void* arg);
    void checkCoroutineStacks(int fd, int events, void* arg);

    enum {
        kDefaultNewConnectionQueueCapacity = 1000,
        kDefaultPendingTaskQueueCapacity = 200000,
        kDefaultKeepAliveTaskQueueCapacity = 1000,
        kDefaultPendingTaskCoroutineNumber = 512,
        kDefaultKeepAliveTaskCoroutineNumber = 64,
        kDefaultConnectionPoolSize = 1024,
        kDefaultRpcControllerPoolSize = 500000,
    };

    ServerOption opt_;
    std::shared_ptr<Poller> poller_;  
    std::shared_ptr<Codec> codec_;

    // Connection from client will be delivered to worker by watcher.
    moodycamel::ConcurrentQueue<NewConnectionInfo> new_conn_queue_;

    // Network request packed as task is enqueued by worker thread itself,
    // pending task is enqueued by other threads,
    // all of them will be processed by pending_task_coroutines_.
    moodycamel::ConcurrentQueue<std::function<void()>> pending_task_queue_;
    // Used to wake up worker thread
    int wakeup_fd_;

    moodycamel::ConcurrentQueue<std::function<void()>> keepalive_task_queue_;

    // Note: fixed size, avoid OOM
    std::shared_ptr<ResourcePool<Connection>> conn_pool_;

    // tcp connection, key:fd
    std::unordered_map<int, std::shared_ptr<Connection>> conn_map_;
    // be available to moniter conn num by watcher thread
    std::atomic<size_t> conn_num_{0};

    // Worker thread
    std::thread thread_;
    std::atomic<pid_t> tid_{0};

    // Cocoutine scheduler
    std::shared_ptr<Scheduler> scheduler_;

    std::vector<CoroutinePtr> pending_task_coroutines_;

    std::vector<CoroutinePtr> keepalive_task_coroutines_;

    // Make sure global env of protobuf has been initialized completely
    // in this function, eg: manual call T::descriptor().
    PrepareProtobufCallback prepare_protobuf_callback_;

    // rpc clients connected to target service, key:target service name
    std::unordered_map<std::string, RpcClientPool> rpc_clients_;

    std::shared_ptr<ResourcePool<RpcController>> rpc_controller_pool_;

    static thread_local Worker* current_worker_;
};

template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
bool Worker::registerCallback(std::function<void(const std::shared_ptr<REQ>&,
        const std::shared_ptr<RSP>&)> callback) {
    using DispatcherType = typename DispatcherTrait<PROTO_TYPE>::DispatcherType;
    
    std::shared_ptr<Protocol> protocol = codec_->getProtocol(PROTO_TYPE);
    if (!protocol) {
        LOG_ERROR("registerCallback protocol type error");
        return false;
    }

    auto dispatcher = std::static_pointer_cast<DispatcherType>(
            protocol->getDispatcher());

    dispatcher->template registerCallback<REQ,RSP>(callback); 

    LOG_INFO("registerCallback reqUri:{}", static_cast<uint32_t>(REQ::URI));
    return true;
}

template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
bool Worker::registerPendingCallback(uint64_t request_id,
        const std::function<void(const std::shared_ptr<RSP>&)>& callback) {
    using DispatcherType = typename DispatcherTrait<PROTO_TYPE>::DispatcherType;

    auto protocol = codec_->getProtocol(PROTO_TYPE);
    if (!protocol) {
        return false;
    }

    auto dispatcher = std::static_pointer_cast<DispatcherType>(
        protocol->getDispatcher());

    dispatcher->template registerPendingCallback<REQ, RSP>(
        request_id, callback);

    return true;
}

template<ProtocolType PROTO_TYPE>
void Worker::unregisterPendingCallback(uint64_t request_id) {
    using DispatcherType = typename DispatcherTrait<PROTO_TYPE>::DispatcherType;

    auto protocol = codec_->getProtocol(PROTO_TYPE);
    if (!protocol) {
        return;
    }

    auto dispatcher = std::static_pointer_cast<DispatcherType>(
        protocol->getDispatcher());
    if (!dispatcher) {
        return;
    }

    dispatcher->template unregisterPendingCallback(request_id);

    return;
}

} // namespace dandelion

#endif // __WORKER_H__