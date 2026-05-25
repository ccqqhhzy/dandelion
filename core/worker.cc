// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <cassert>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <google/protobuf/descriptor.h>

#include "worker.h"
#include "connection.h"
#include "compiler.h"
#include "socket.h"
#include "common/log.h"
#include "common/util.h"
#include "coroutine/scheduler.h"
#include "client/rpc_client.h"
#include "heartbeat.pb.h"


using namespace std;
using namespace dandelion;

thread_local Worker* Worker::current_worker_ = nullptr;

Worker::Worker(const ServerOption& opt)
    : opt_(opt), 
      poller_(std::make_shared<Poller>()),
      codec_(std::make_shared<Codec>()),
      new_conn_queue_(kDefaultNewConnectionQueueCapacity),
      pending_task_queue_(kDefaultPendingTaskQueueCapacity),
      wakeup_fd_(-1),
      keepalive_task_queue_(kDefaultKeepAliveTaskQueueCapacity),
      conn_pool_(std::make_shared<ResourcePool<Connection>>(
        opt.common_option_.worker_conn_pool_size > 0 ?
        opt.common_option_.worker_conn_pool_size : 
        kDefaultConnectionPoolSize)),
      scheduler_(nullptr),
      rpc_controller_pool_(std::make_shared<ResourcePool<RpcController>>(
        kDefaultRpcControllerPoolSize)) {
    if (Util::registerSignal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        ::signal(SIGPIPE, SIG_IGN);
    }
}

Worker::~Worker() {
    stop();
    if (thread_.joinable()) {
        thread_.join();
    }

    if (wakeup_fd_ >= 0) {
        close(wakeup_fd_);
    }
}

Worker* Worker::current() {
    return current_worker_;
}

void Worker::setCurrent(Worker* worker) {
    current_worker_ = worker;
}

void Worker::start() {
    prepare();

    thread_ = std::thread( [&]() { this->run(); } );
}

void Worker::run() {
    initializeProtobufEnv();

    scheduler_ = Scheduler::getLocalScheduler();

    Worker::setCurrent(this);
    tid_.store(syscall(SYS_gettid));

    createKeepAliveTaskCoroutines();

    createPendingTaskCoroutines();

    while (!stopRequested()) {
        // If there are pending tasks, wakeup eventloop, 
        // then work cocoutines will be resumed to consume task.
        // (eg, coProcessPendingTasks() consume 100 tasks everytime, 
        //  1024 work coroutines consume 1024*10 tasks, 
        //  there's maybe some tasks remind in pending queue)
        if (pending_task_queue_.size_approx() > 0) {
            poller_->setWaitTime(0);
        } else {
            poller_->setWaitTime(10);
        }

        poller_->dispatchEvents();

        processNewConnection();

        resumeCoroutines();

        scheduler_->runReadyCoroutines();

        doRecycle();
    }
}

bool Worker::prepare() {
    poller_->setWaitTime(10);

    // Wakeup worker thread to accept connection and process pending task.
    wakeup_fd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakeup_fd_ < 0) {
        LOG_ERROR("create wakeup_fd_ failed, eventfd err:{}", strerror(errno));
        return false;
    }

    poller_->setFdReadCallback(wakeup_fd_, 
        [this](int fd, int events, void* arg) {
            onReadWakeUpFd();
        }, 
        nullptr);    
    poller_->addFd(wakeup_fd_, EV_READ);

    // Create rpc_clients
    for (auto & client_opt : opt_.target_service_options_) {
        auto service_name = client_opt.target_service.service_name;
        for (size_t i = 0; i < client_opt.max_client_num; ++i) {
            auto client = std::make_shared<RpcClient>(
                shared_from_this(), client_opt, opt_.common_option_);
            if (client->ok()) {
                rpc_clients_[service_name].push(client);
            }
        }
        rpc_clients_[service_name].updateHealthyClients();
    }

    // Check idle connections, time interval: [1s,60s], default:5s
    uint64_t time_interval_ms = 5000;
    if (opt_.common_option_.check_idle_connection_interval_ms >= 1000 &&
        opt_.common_option_.check_idle_connection_interval_ms <= 60000) {
        time_interval_ms = opt_.common_option_.check_idle_connection_interval_ms;
    }
    poller_->addTimer(time_interval_ms, true,
        std::bind(&Worker::checkIdleConnections, this, std::placeholders::_1,
            std::placeholders::_2, std::placeholders::_3), this);

    // Keep alive, time interval: [1s,60s], default:10s
    time_interval_ms = 10000;
    if (opt_.common_option_.keep_alive_interval_ms >= 1000 &&
        opt_.common_option_.keep_alive_interval_ms <= 60000) {
        time_interval_ms = opt_.common_option_.keep_alive_interval_ms;
    }
    poller_->addTimer(time_interval_ms, true, 
        std::bind(&Worker::keepAliveRpcClients, this, std::placeholders::_1,
            std::placeholders::_2, std::placeholders::_3), this);

    uint64_t stack_shrink_interval_ms = 30000;
    poller_->addTimer(stack_shrink_interval_ms, true, 
        std::bind(&Worker::checkCoroutineStacks, this, std::placeholders::_1,
            std::placeholders::_2, std::placeholders::_3), this);

    return true;
}

void Worker::initializeProtobufEnv() {
    // Make sure global env of protobuf has been initialized completely.
    // if not, multi coroutine call coSyncCall() using T::descriptor() 
    // to send protobuf request will cause segmentation fault.
    GOOGLE_PROTOBUF_VERIFY_VERSION;
    google::protobuf::DescriptorPool::generated_pool();

    HeartbeatReq::descriptor();
    HeartbeatRsp::descriptor();

    if (prepare_protobuf_callback_) {
        prepare_protobuf_callback_();
    }
}

void Worker::createKeepAliveTaskCoroutines() {
    for (size_t i = 0; i < kDefaultKeepAliveTaskCoroutineNumber; ++i) {
        auto co = scheduler_->start("keepalive_task_co_" + std::to_string(i), 
            [this]() {
                coProcessKeepAliveTasks();
            });

        if (co) {
            keepalive_task_coroutines_.push_back(co);
        }
    }
}

void Worker::coProcessKeepAliveTasks() {
    while (!stopRequested()) {
        std::function<void()> task;
        if (keepalive_task_queue_.try_dequeue(task)) {
            task();
        } else {
            scheduler_->yield();
        }
    }
}

void Worker::createPendingTaskCoroutines() {
    size_t worker_coroutine_num = opt_.common_option_.worker_coroutine_num;
    if (worker_coroutine_num <= 0 ||
        worker_coroutine_num > kDefaultPendingTaskCoroutineNumber) {
        worker_coroutine_num = kDefaultPendingTaskCoroutineNumber;
    }

    for (size_t i = 0; i < worker_coroutine_num; ++i) {
        auto co = scheduler_->start("pending_task_co_" + std::to_string(i), 
            [this]() {
                coProcessPendingTasks();
            });

        if (co) {
            pending_task_coroutines_.push_back(co);
        }
    }

    LOG_INFO("create co, worker_coroutine_num:{}", worker_coroutine_num);
}

void Worker::coProcessPendingTasks() {
    while (!stopRequested()) {
        // prefer cooperative rather than greedy
        const int batch_size = 100;
        int processed_count = 0;
        std::function<void()> task;

        while (processed_count < batch_size && 
                pending_task_queue_.try_dequeue(task)) {
            if (task) {
                task();
            }
            ++processed_count;
        }

        scheduler_->yield();
    }
}

void Worker::processNewConnection() {
    NewConnectionInfo new_conn;
    while (new_conn_queue_.try_dequeue(new_conn)) {
        if (new_conn.fd > 0) {
            acceptNewConnection(new_conn);
        }
    }
}

void Worker::resumeCoroutines() {
    for (size_t i = 0; i < keepalive_task_coroutines_.size(); ++i) {
        if (keepalive_task_queue_.size_approx() != 0) {
            scheduler_->resume(keepalive_task_coroutines_[i]);
        } else {
            break;
        }
    }

    for (size_t i = 0; i < pending_task_coroutines_.size(); ++i) {
        if (pending_task_queue_.size_approx() != 0) {
            scheduler_->resume(pending_task_coroutines_[i]);
        } else {
            break;
        }
    }
}

auto Worker::clearConnAndEraseFromConnMap(
        const std::shared_ptr<Connection>& conn) {
    if (!conn) {
        return conn_map_.end();
    }

    int fd = conn->getFd();

    poller_->delFd(fd);
    conn->reset();
    conn_num_.fetch_sub(1);

    auto it = conn_map_.find(fd);
    if (it != conn_map_.end()) {
        // Refcount of shared_ptr will -1 after erase()
        return conn_map_.erase(it);
    }
    return conn_map_.end();
}

void Worker::checkIdleConnections(int fd, int events, void* arg) {
    time_t now = time(nullptr);
    const time_t idle_connection_timeout = 
        opt_.common_option_.idle_connection_timeout;

    auto it = conn_map_.begin();
    while (it != conn_map_.end()) {
        int fd = it->first;
        std::shared_ptr<Connection>& conn = it->second;
        if (!conn || conn->getStatus() == ConnStatus::None) {
            ++it;
            continue;
        }

        if (conn->getStatus() == ConnStatus::Broken) {
            LOG_INFO("connection already broken, fd:{},remote ip:{}, port:{}",
                fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
            it = clearConnAndEraseFromConnMap(conn);
            continue;
        }

        if (now - conn->getLastActiveTime() > idle_connection_timeout) {
            LOG_INFO("gracefully closing idle connection, "
                "fd:{}, remote ip:{}, port:{}",
                fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);

            // Attempt shutdown gracefully
            if (conn->hasPendingRsp()) {
                conn->tcpSend();
                if (conn->hasPendingRsp()) {
                    // re-check later
                    conn->updateLastActiveTime(now);
                    ++it;
                    continue;
                }
            }

            LOG_INFO("close idle connection, fd:{}, remote ip:{}, port:{}",
                fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);

            // There is no pending data, so close the connection.
            shutdown(conn->getFd(), SHUT_WR);
            it = clearConnAndEraseFromConnMap(conn);
        } else {
            ++it;
        }
    }
}

void Worker::keepAliveRpcClients(int fd, int events, void* arg) {
    for (auto& rpc_client : rpc_clients_) {
        rpc_client.second.updateHealthyClients();

        auto clients = rpc_client.second.getAllClients();

        for (auto& client : clients) {
            keepalive_task_queue_.enqueue([client]() {
                client->coKeepAlive();
            });
        }
    }
}

void Worker::notifyNewConnection(const NewConnectionInfo& new_conn) {
    if (conn_map_.size() >= opt_.common_option_.worker_max_conn_num) {
        LOG_INFO("refuse connection, limited num:{}, fd:{}, ip:{}, port:{}",
            opt_.common_option_.worker_max_conn_num, new_conn.fd,
            new_conn.remote_addr.ip, new_conn.remote_addr.port);
        close(new_conn.fd);
        return;
    }

    new_conn_queue_.enqueue(new_conn);

    // Wakeup worker thread
    uint64_t value = 1;
    int ret = ::write(wakeup_fd_, &value, sizeof(value));
    (void)ret;
}

void Worker::enqueueRequestTask(std::function<void()> task) {
    pending_task_queue_.enqueue(std::move(task));
}

void Worker::enqueueInLoop(std::function<void()> task) {
    pending_task_queue_.enqueue(std::move(task));

    // Wakeup worker thread
    if (!isInLoopThread()) {
        uint64_t value = 1;
        int ret = ::write(wakeup_fd_, &value, sizeof(value));
        (void)ret;
    }
}

bool Worker::isInLoopThread() const {
    return thread_.get_id() == std::this_thread::get_id();
}

void Worker::onReadWakeUpFd() {
    uint64_t count = 0;
    if (read(wakeup_fd_, &count, sizeof(count)) < 0) {
        LOG_ERROR("read wakeup_fd_ failed, err:{}", strerror(errno));
    }
}

void Worker::doRecycle() {
    conn_pool_->doRecycle();
    rpc_controller_pool_->doRecycle();
}

void Worker::acceptNewConnection(const NewConnectionInfo& new_conn) {
    int acceptfd = new_conn.fd;
    Socket::setNonBlocking(acceptfd);
    Socket::setNoDelay(acceptfd);

    auto conn = conn_pool_->get();
    if (!conn) {
        close(acceptfd);
        LOG_ERROR("conn_pool get failed, acceptfd:{}", acceptfd);
        return;
    }

    conn->reset();
    conn->setFd(acceptfd);
    conn->setStatus(ConnStatus::Ok);
    conn->updateLastActiveTime(time(nullptr));
    conn->setFamily(new_conn.family);
    conn->setEnableChecksum(opt_.common_option_.enable_checksum);

    AddrInfo* addr = conn->getRemoteAddr();
    strncpy(addr->ip, new_conn.remote_addr.ip, sizeof(addr->ip) - 1);
    addr->ip[sizeof(addr->ip) - 1] = '\0';
    addr->port = new_conn.remote_addr.port;

    conn_map_[acceptfd] = conn;
    conn_num_.fetch_add(1);

    poller_->setFdReadCallback(acceptfd, 
        [this, acceptfd](int fd, int events, void* arg) {
            onRead(acceptfd, events, conn_map_[acceptfd]);
        }, 
        nullptr);
    poller_->setFdWriteCallback(acceptfd, 
        [this, acceptfd](int fd, int events, void* arg) {
            onWrite(acceptfd, events, conn_map_[acceptfd]);
        }, 
        nullptr);

    poller_->addFd(acceptfd, EV_READ);
        
    LOG_INFO("acceptfd:{},remote ip:{},port:{}", 
        acceptfd, new_conn.remote_addr.ip, new_conn.remote_addr.port);
}

void Worker::onRead(int fd, int events, 
                    const std::shared_ptr<Connection>& conn) {
    bool is_update = false;

    if (conn->tcpRecv()) {
        if (!codec_->processMessage(conn.get())) {
            LOG_ERROR("processMessage fail,delFd fd:{},client ip:{},port:{}",
                fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
            clearConnAndEraseFromConnMap(conn);
            return;
        }
        is_update = true;
    }

    if (conn->hasPendingRsp()) {
        conn->tcpSend();
        if (conn->hasPendingRsp()) {
            if (!(events & EV_WRITE)) {
                poller_->addEvent(fd, EV_WRITE);
            }
        } else {
            if (events & EV_WRITE) {
                poller_->delEvent(fd, EV_WRITE);
            }
        }
        is_update = true;
    }

    if (is_update) {
        conn->updateLastActiveTime(time(nullptr));
    }

    if (conn->getStatus() == ConnStatus::Broken) {
        LOG_INFO("sock broken! delFd fd:{},client ip:{},port:{}", 
            fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
        clearConnAndEraseFromConnMap(conn);
        return;
    }
}

void Worker::onWrite(int fd, int events, 
                     const std::shared_ptr<Connection>& conn) {
    if (conn->hasPendingRsp()) {
        if (!conn->tcpSend()) {
            LOG_ERROR("tcpSend err, delFd fd:{},client ip:{},port:{}",
                fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
            clearConnAndEraseFromConnMap(conn);
            return;
        }

        if (!conn->hasPendingRsp()) {
            poller_->delEvent(fd, EV_WRITE);
        }
        conn->updateLastActiveTime(time(nullptr));
    }

    if (conn->getStatus() == ConnStatus::Broken) {
        LOG_INFO("sock broken! delFd fd:{},client ip:{},port:{}", 
            fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
        clearConnAndEraseFromConnMap(conn);
        return;
    }
}

shared_ptr<RpcClient> Worker::getRpcClient(const string& service_name) {
    if (service_name.empty()) {
        return nullptr;
    }

    auto it = rpc_clients_.find(service_name);
    if (it == rpc_clients_.end()) {
        return nullptr;
    }

    return it->second.get();
}

void Worker::checkCoroutineStacks(int fd, int events, void* arg) {
    for (auto& co : pending_task_coroutines_) {
        if (co) {
            co->tryShrinkStack();
        }
    }

    for (auto& co : keepalive_task_coroutines_) {
        if (co) {
            co->tryShrinkStack();
        }
    }
}
