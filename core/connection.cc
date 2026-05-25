// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <sys/socket.h>

#include "connection.h"
#include "common/log.h"


using namespace dandelion;

Connection::Connection(int fd, uint32_t bufSize) 
    : sockfd_(fd), 
      status_(ConnStatus::None),
      family_(AF_INET),
      rcvbuf_(std::make_unique<Buffer>(bufSize)),
      sndbuf_(std::make_unique<Buffer>(bufSize)),
      enable_checksum_(false) {
}

Connection::~Connection() {
    close();
}

void Connection::close() {
    if (sockfd_ >= 0) {
        ::close(sockfd_);
        sockfd_ = -1;
    }
    status_ = ConnStatus::None;
}

ssize_t Connection::myRecv(int fd, char *buf, size_t len, FdError& fd_err) {
    ssize_t ret = 0;
    ssize_t rlen = 0;
    if (len <= 0) {
        return 0;
    }

    while (true) {
        rlen = ::recv(fd, buf + ret, len - ret, 0);
        if (rlen == 0) {
            LOG_INFO("rlen = 0, fd closed! fd:{}", fd);
            fd_err = FdError::Broken;
            break;
        } else if (rlen < 0) {
            int err = errno;
            if (EINTR == err) {
                continue;
            } else if (err == EAGAIN || err == EWOULDBLOCK) {
                fd_err = FdError::None;
                break;
            } else {
                LOG_ERROR("recv failed! fd:{},errno:{}", fd, err);
                ret = -1;
                fd_err = FdError::Other;
                break;
            }
        }

        ret += rlen;
        if (ret == (ssize_t)len) {
            break;
        }
    }

    return ret;
}

ssize_t Connection::mySend(int fd, char *buf, size_t len, FdError& fd_err) {
    ssize_t ret = 0;
    if (len <= 0) {
        return 0;
    }

    ssize_t slen = 0;
    while (true) {
        slen = ::send(fd, buf + ret, len - ret, 0);
        if(slen < 0) {
            int err = errno;
            if (err == EINTR)
                continue;
            else if(err == EAGAIN || err == EWOULDBLOCK) {
                break;
            } else {
                //LOG_ERROR("send failed! fd:{},errno:{}", fd, err);
                ret = -1;
                fd_err = FdError::Other;
                break;
            }
        }

        ret += slen;
        if (ret == (ssize_t)len) {
            break;
        }
    }

    return ret;
}

bool Connection::tcpRecv() {
    if (!rcvbuf_) {
        return false;
    }

    uint32_t free_size = rcvbuf_->getFreeSize();
    char *start = rcvbuf_->getWritePtr();
    if (nullptr == start || free_size == 0) {
        return false;
    }
    
    FdError fd_err = FdError::None;
    ssize_t len = myRecv(sockfd_, start, free_size, fd_err);
    
    if (fd_err == FdError::Broken || fd_err == FdError::Other) {
        status_ = ConnStatus::Broken;
        return false;
    }

    if (len < 0) {
        return false;
    }
    
    rcvbuf_->setWriteSize(len);    
    return true;
}

bool Connection::tcpSend() {
    if (!sndbuf_) {
        return false;
    }

    int data_size = sndbuf_->size();
    char *start = sndbuf_->getReadPtr();
    if (!start) {
        return false;
    }

    if (0 == data_size) {
        return true;
    }

    FdError fd_err = FdError::None;
    ssize_t len = mySend(sockfd_, start, data_size, fd_err);
    
    if (fd_err == FdError::Broken || fd_err == FdError::Other) {
        status_ = ConnStatus::Broken;
        return false;
    }

    if (len < 0) {
        return false;
    }
    
    sndbuf_->setReadSize(len);
    return true;
}

bool Connection::intoSndBuf(const char* inbuff, uint32_t len) {
    return sndbuf_ && sndbuf_->in(inbuff, len);
}

bool Connection::outRcvBuf(char* outbuff, uint32_t len) {
    return rcvbuf_ && rcvbuf_->out(outbuff, len);
}
