// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.


#include <sys/epoll.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <cassert>
#include <sstream>

#include "console.h"
#include "connection.h"
#include "compiler.h"
#include "socket.h"
#include "common/log.h"
#include "common/util.h"


using namespace std;
using namespace dandelion;

void ConsoleCommand::registerCommand(const std::string& command_name, 
                                     Command command, 
                                     const std::string& help) {
    commands_[command_name] = {command, help};
}
    
std::string ConsoleCommand::execute(const std::vector<std::string>& args) {
    if (args.empty()) {
        return "";
    }
    
    auto command_name = args[0];
    auto it = commands_.find(command_name);
    if (it == commands_.end()) {
        return "unknown command!";
    }
    
    return it->second.command(args);
}

std::string ConsoleCommand::getHelp(const std::string& command_name) const {
    auto command_info = commands_.find(command_name);
    if (command_info == commands_.end()) {
        return "unknown command!";
    }

    return command_info->second.help;
}
    
std::string ConsoleCommand::showHelp() const {
    std::string help = "available commands:\n";
    for (auto& [name, cmd] : commands_) {
        help += " " + name + " - " + cmd.help + "\r\n";
    }

    return help;
}


Console::Console(const CommonOption& opt)
    : opt_(opt), 
      listenfd_(-1),
      poller_(new Poller()),
      conn_pool_(std::make_shared<ResourcePool<Connection>>(
        kDefaultConsoleConnectionPoolSize)) {
    presetCommand();
}

Console::~Console() {
    stop();
    if (thread_.joinable()) {
        thread_.join();
    }

    if (listenfd_ > 0) {
        close(listenfd_);
    }
}

void Console::registerCommand(const std::string& command_name, 
                              ConsoleCommand::Command command, 
                              const std::string& help) {
    console_command_.registerCommand(command_name, command, help);
}

void Console::start() {
    prepare();

    thread_ = std::thread( [&]() { this->run(); } );
}

void Console::run() {
    while (!stopRequested()) {
        poller_->dispatchEvents();
    }
}

void Console::prepare() {
    poller_->setWaitTime(10);

    // listen port
    const char *ip = "127.0.0.1";
    uint16_t port = opt_.console_port;

    if (!listenOnAddress(ip, port, listenfd_)) {
        LOG_ERROR("listenOnAddress failed, ip:{}, port:{}", ip, port);
        ::exit(EXIT_FAILURE);
    }

    poller_->setFdReadCallback(listenfd_,
        std::bind(&Console::onAccept, this, std::placeholders::_1, 
            std::placeholders::_2, std::placeholders::_3), this);
    poller_->addFd(listenfd_, EV_READ);

    LOG_INFO("console listen ok, ip:{},port:{},fd:{}", ip, port, listenfd_);
}

bool Console::listenOnAddress(const char* ip, uint16_t port, int& listenfd) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    Socket::setReuseAddr(fd);

    struct sockaddr_in sa = {};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    inet_pton(AF_INET, ip, &sa.sin_addr);

    if (::bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        LOG_ERROR("IPv4 bind failed, fd:{},err:{}", fd, strerror(errno));
        return false;
    }

    if (::listen(fd, 4096) < 0) {
        LOG_ERROR("listen failed, fd:{},err:{}", fd, strerror(errno));
        return false;
    }

    listenfd = fd;
    Socket::setNonBlocking(listenfd);

    return true;
}

void Console::onAccept(int fd, int events, void* arg) {
    while (true) {
        struct sockaddr_storage clientAddr;
        socklen_t addrLen = sizeof(clientAddr);

        int acceptfd = ::accept(fd, (struct sockaddr*)&clientAddr, &addrLen);
        if (acceptfd < 0) {
            if (EAGAIN == errno || EWOULDBLOCK == errno) {
                return;
            } else if (EINTR == errno) {
                continue;
            } else {
                LOG_ERROR("accept failed! listedfd:{},err:{}",
                    fd, strerror(errno));
                continue;
            }
        }

        Socket::setNonBlocking(acceptfd);

        NewConnectionInfo new_conn;
        new_conn.fd = acceptfd;
        new_conn.family = clientAddr.ss_family;
    
        struct sockaddr_in *sin = (struct sockaddr_in *)&clientAddr;
        inet_ntop(AF_INET, &sin->sin_addr, new_conn.remote_addr.ip, 
                  AddrInfo::IP_SIZE);
        new_conn.remote_addr.port = ntohs(sin->sin_port);

        auto conn = conn_pool_->get();
        if (!conn) {
            close(acceptfd);
            LOG_ERROR("conn_pool get failed!acceptfd:{},remote ip:{},port:{}", 
                acceptfd, new_conn.remote_addr.ip, new_conn.remote_addr.port);
            return;
        }

        conn->reset();
        conn->setFd(acceptfd);
        conn->setStatus(ConnStatus::Ok);
        conn->updateLastActiveTime(time(nullptr));
        conn->setFamily(new_conn.family);

        AddrInfo* addr = conn->getRemoteAddr();
        strncpy(addr->ip, new_conn.remote_addr.ip, sizeof(addr->ip) - 1);
        addr->ip[sizeof(addr->ip) - 1] = '\0';
        addr->port = new_conn.remote_addr.port;

        conn_map_[acceptfd] = conn;

        poller_->setFdReadCallback(acceptfd, 
            [this, acceptfd](int fd, int events, void* arg) {
                onRead(acceptfd, events, conn_map_[acceptfd]);
            }, 
            nullptr);
        poller_->addFd(acceptfd, EV_READ);
        
        LOG_INFO("accept ok! acceptfd:{},remote ip:{},port:{}", 
            acceptfd, new_conn.remote_addr.ip, new_conn.remote_addr.port);
    }
}

void Console::onRead(int fd, int events, 
                     const std::shared_ptr<Connection>& conn) {
    if (conn->tcpRecv()) {
        processTelnetData(conn);
    }

    if (conn->getStatus() == ConnStatus::Broken) {
        LOG_INFO("sock broken! delFd fd:{},client ip:{},port:{}", 
            fd, conn->getRemoteAddr()->ip, conn->getRemoteAddr()->port);
        clearConnAndEraseFromConnMap(conn);
        return;
    }    
}

void Console::processTelnetData(const std::shared_ptr<Connection>& conn) {
    Buffer* rcvbuf = conn->getRcvBuf();
    if (!rcvbuf || rcvbuf->size() == 0) {
        return;
    }

    while (true) {
        char* data = rcvbuf->getReadPtr();
        uint32_t data_len = rcvbuf->size();
        
        // find '\n' position
        char* newline_pos = nullptr;
        uint32_t line_len = 0; // not include '\n'
        
        for (uint32_t i = 0; i < data_len; ++i) {
            if (data[i] == '\n') {
                newline_pos = &data[i];
                line_len = i;
                break;
            }
        }

        // no complete line, wait for next read
        if (!newline_pos) {
            break; 
        }

        // filter IAC and NULL character, need copy the data to filter
        std::string raw_line(data, line_len);
        std::string clean_line;
        clean_line.reserve(raw_line.size());
        
        for (uint32_t i = 0; i < raw_line.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(raw_line[i]);
            
            if (c == 0xFF) { // IAC
                // skip IAC and one or two char behind IAC
                if (i + 2 < raw_line.size()) {
                    i += 2;
                } else if (i + 1 < raw_line.size()) {
                    i += 1;
                }
                continue;
            }
            
            if (c == 0x00) continue;
            
            clean_line += c;
        }

        // usually end with \r\n , filter \r
        if (!clean_line.empty() && clean_line.back() == '\r') {
            clean_line.pop_back();
        }

        // split to args
        if (!clean_line.empty()) {
            std::vector<std::string> args;
            std::istringstream iss(clean_line);
            std::string token;
            while (iss >> token) {
                args.push_back(token);
            }

            if (!args.empty()) {
                executeCommand(conn, args);
            }
        }

        // read len: line_len + '\n'
        rcvbuf->setReadSize(line_len + 1);
    }
}

void Console::executeCommand(const std::shared_ptr<Connection>& conn, 
                             const std::vector<std::string>& args) {
    if (args.empty()) {
        return;
    }

    std::string result = console_command_.execute(args);

    if (result.empty()) {
        return;
    }

    result += "\r\n";

    if (!conn->intoSndBuf(result.c_str(), result.length())) {
        return;
    }

    if (!conn->tcpSend()) {
        return;
    }
}

void Console::clearConnAndEraseFromConnMap(
        const std::shared_ptr<Connection>& conn) {
    if (!conn) {
        return;
    }

    int fd = conn->getFd();

    poller_->delFd(fd);
    conn->reset();

    auto it = conn_map_.find(fd);
    if (it != conn_map_.end()) {
        conn_map_.erase(it);
    }
}

void Console::presetCommand() {
    // help command
    console_command_.registerCommand("help", 
        [&](const std::vector<std::string>& args) -> std::string {
            return helpCommand(args);
        }, 
        "show available commands");

    // switch log level command
    // level name defined in third_party\spdlog\include\spdlog\common.h
    console_command_.registerCommand("switch_log_level", 
        [&](const std::vector<std::string>& args) -> std::string {
            return switchLogLevelCommand(args);
        }, 
        "cmd fmt:switch_log_level <level_name> , "
        "level_name: debug, info, warning, error");
}

std::string Console::helpCommand(const std::vector<std::string>& args) {
    return console_command_.showHelp();
}

std::string Console::switchLogLevelCommand(const std::vector<std::string>& args) {
    std::string command_name = args[0];

    if (args.size() < 2) {
        return console_command_.getHelp(command_name);
    }
    
    spdlog::level::level_enum log_level = spdlog::level::from_str(args[1]);
    setLogLevel(log_level);

    return "switch log level ok!";
}
