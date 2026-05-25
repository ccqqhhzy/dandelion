// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __SERVER_H__
#define __SERVER_H__

#include "worker.h"
#include "watcher.h"
#include "console.h"

namespace dandelion {


class Server {
public:
    explicit Server(const std::vector<option>& vec_opt);

    template<typename REQ, typename RSP, ProtocolType PROTO_TYPE>
    bool registerCallback(std::function<void(const std::shared_ptr<REQ>&,
                          const std::shared_ptr<RSP>&)> callback);

    void registerConsoleCommand(const std::string& command_name, 
                                ConsoleCommand::Command command, 
                                const std::string& help);

    void setPrepareProtobufCallback(PrepareProtobufCallback callback) {
        prepare_protobuf_callback_ = std::move(callback);
    }
    
    void run(void);

private:
    Server() {}

    void createWorkers(void);

    void presetConsoleCommand();
    std::string checkStatus();

    ServerOption opt_;

    std::vector<std::shared_ptr<Worker>> workers_;

    std::unique_ptr<Console> console_;

    std::unique_ptr<Watcher> watcher_;

    PrepareProtobufCallback prepare_protobuf_callback_;

    // watcher deliver acceptfd to worker by round-robin
    std::atomic<size_t> next_worker_{0};
};


template<typename REQ, typename RSP, ProtocolType PROTO_TYP>
bool Server::registerCallback(std::function<void(const std::shared_ptr<REQ>&,
                              const std::shared_ptr<RSP>&)> callback) {
    for (auto& worker : workers_) {
        if (!worker->registerCallback<REQ, RSP, PROTO_TYP>(callback)) {
            LOG_ERROR("register callback failed, req uri:{}", 
                static_cast<uint32_t>(REQ::URI));
            return false;
        }
    }
    return true;
}

} // namespace dandelion
#endif //__SERVER_H__
