// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __CONNECTION_H__
#define __CONNECTION_H__

#include <memory>
#include <unistd.h>
#include <sys/types.h>

#include "buffer.h"
#include "poller.h"


namespace dandelion {

enum class FdError {
    None = 0,
    Broken,
    Other,
};

enum class ConnStatus {
    None = 0,
    Ok,
    Broken,
};

struct AddrInfo {
    static constexpr size_t IP_SIZE = 128;
    char ip[IP_SIZE];
    uint32_t port;
};

struct NewConnectionInfo {
    int fd;
    AddrInfo local_addr;
    AddrInfo remote_addr;
    int family;
};

class Connection {
public:
    explicit Connection(int fd = -1, 
                        uint32_t bufSize = Buffer::BUF_DEFAULT_SIZE);
    Connection(const Connection& c) = delete;
    Connection& operator = (const Connection& c) = delete;
    ~Connection();

    void close();
    void setFd(int fd) { sockfd_ = fd; }
    int getFd() const { return sockfd_; }
    void setStatus(ConnStatus status) { status_ = status; }
    ConnStatus getStatus() const { return status_; }
    bool isOk() const { return status_ == ConnStatus::Ok; }
    bool isEquel(int fd) { return sockfd_ == fd; }
    void setFamily(int family) { family_ = family; }
    int getFamily() const { return family_; }
    void updateLastActiveTime(time_t t) { last_active_time_ = t; }
    time_t getLastActiveTime() const { return last_active_time_; }

    static ssize_t myRecv(int fd, char *buf, size_t len, FdError& fd_err);
    static ssize_t mySend(int fd, char *buf, size_t len, FdError& fd_err);

    bool tcpRecv();
    bool tcpSend();

    bool intoSndBuf(const char* inbuff, uint32_t len);
    bool outRcvBuf(char* outbuff, uint32_t len);
    Buffer* getSndBuf() { return sndbuf_.get(); }
    Buffer* getRcvBuf() { return rcvbuf_.get(); }
    bool hasPendingRsp() { return sndbuf_->size() > 0; }

    AddrInfo* getRemoteAddr() { return &remote_addr_; }
    AddrInfo* getLocalAddr() { return &local_addr_; }

    void setEnableChecksum(bool enable) { enable_checksum_ = enable; }
    bool getEnableChecksum() const { return enable_checksum_; }

    void reset() {
        close();
        rcvbuf_->reset();
        sndbuf_->reset();
        last_active_time_ = 0;
        status_ = ConnStatus::None;
    }

private:
    int sockfd_;
    ConnStatus status_;
    int family_;

    std::unique_ptr<Buffer> rcvbuf_;
    std::unique_ptr<Buffer> sndbuf_;
    
    AddrInfo remote_addr_;
    AddrInfo local_addr_;

    time_t last_active_time_;

    // checksum message when it is sent
    bool enable_checksum_;
};

} // namespace dandelion

#endif /*__CONNECTION_H__*/

