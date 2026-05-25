// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __CONSOLE_H__
#define __CONSOLE_H__ 

#include <vector>
#include <unordered_map>
#include <thread>
#include <atomic>

#include "codec.h"
#include "poller.h"
#include "option.h"
#include "common/resource_pool.h"
#include "common/stoppable.h"
#include "dispatcher_base/dispatcher_traits.h"


namespace dandelion {


class ConsoleCommand {
public:
    using Command = std::function<std::string(const std::vector<std::string>&)>;
    
    void registerCommand(const std::string& command_name, 
                         Command command, 
                         const std::string& help);
    
    std::string execute(const std::vector<std::string>& args);

    std::string getHelp(const std::string& command_name) const;
    
    std::string showHelp() const;
    
private:
    struct CommandInfo {
        Command command;
        std::string help;
    };

    std::unordered_map<std::string, CommandInfo> commands_;
};


class Console : public Stoppable {
public:
    explicit Console(const CommonOption& opt);
    virtual ~Console();

    void registerCommand(const std::string& command_name, 
                         ConsoleCommand::Command command, 
                         const std::string& help);

    virtual void run(void) override;

    void start();

private:
    void prepare();
    bool listenOnAddress(const char* ip, uint16_t port, int& listenfd);

    void onAccept(int fd, int events, void* arg);
    void onRead(int fd, int events, const std::shared_ptr<Connection>& conn);

    void processTelnetData(const std::shared_ptr<Connection>& conn);
    void executeCommand(const std::shared_ptr<Connection>& conn, 
                        const std::vector<std::string>& args);

    void clearConnAndEraseFromConnMap(const std::shared_ptr<Connection>& conn);

    void presetCommand();
    std::string helpCommand(const std::vector<std::string>& args);
    std::string switchLogLevelCommand(const std::vector<std::string>& args);

    enum {
        kDefaultConsoleConnectionPoolSize = 16,
    };

    CommonOption opt_;
    int listenfd_;

    std::shared_ptr<Poller> poller_;

    std::thread thread_;

    // Note: fixed size, avoid OOM
    std::shared_ptr<ResourcePool<Connection>> conn_pool_;

    // tcp connection, key:fd
    std::unordered_map<int, std::shared_ptr<Connection>> conn_map_;

    ConsoleCommand console_command_;

};

} // namespace dandelion

#endif // __CONSOLE_H__