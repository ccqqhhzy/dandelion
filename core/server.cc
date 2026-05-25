// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <sstream>
#include "server.h"
#include "rate_limiter.h"
#include "keepalive/heartbeat_service.h"

using namespace dandelion;

Server::Server(const std::vector<option>& vec_opt) {
    opt_.init(vec_opt);
    
    RateLimiter::getInstance().init(opt_.common_option_.shards,
                                    opt_.common_option_.limit_per_shard,
                                    opt_.common_option_.refill_rate);

    createWorkers();

    console_ = std::make_unique<Console>(opt_.common_option_);
    presetConsoleCommand();

    watcher_ = std::make_unique<Watcher>(opt_);

    registerCallback<HeartbeatReq,HeartbeatRsp,ProtocolType::ProtoBuf>(
        std::bind(&HeartbeatService::onHeartbeatReq, 
            &HeartbeatService::getInstance(),
            std::placeholders::_1, std::placeholders::_2));
}

void Server::createWorkers() {
    size_t worker_num = opt_.common_option_.worker_num;
    workers_.reserve(worker_num);

    for (size_t i = 0; i < worker_num; ++i) {
        auto worker = std::make_shared<Worker>(opt_);
        worker->setPrepareProtobufCallback(prepare_protobuf_callback_);
        workers_.push_back(worker);
    }
}

void Server::run() {
    for (auto& worker : workers_) {
        worker->start();
    }

    watcher_->setNewConnectionCallback([this](const NewConnectionInfo& info) {
        // round-robin
        size_t idx = next_worker_.fetch_add(1) % workers_.size();
        workers_[idx]->notifyNewConnection(info);
    });

    watcher_->start();

    console_->start();
}

void Server::registerConsoleCommand(const std::string& command_name, 
                                    ConsoleCommand::Command command, 
                                    const std::string& help) {
    console_->registerCommand(command_name, command, help);
}

void Server::presetConsoleCommand() {
    console_->registerCommand("check_status", 
        [&](const std::vector<std::string>& args) -> std::string {
            return checkStatus();
        }, 
        "check server status");
}

std::string Server::checkStatus() {
    std::stringstream ss;
    ss << "server status:" << "\r\n";
    
    for (auto& worker : workers_) {
        pid_t tid = worker->getTid();
        size_t conn_num = worker->getConnNum();
        size_t task_queue_size = worker->getPendingTaskQueueSize();

        ss << "worker tid:" << tid << ",conn_num:" << conn_num 
            << ",task_queue_size:" << task_queue_size << "\r\n";
    }

    return ss.str();
}
