// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <cstring>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>

#include "socket.h"
#include "common/log.h"
#include "common/util.h"


using namespace dandelion;
using namespace std;

int Socket::setNonBlocking(int sockfd) {
    int flags = fcntl(sockfd, F_GETFL, 0);
    return fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);
}

int Socket::setNoDelay(int sockfd) {
    int optval = 1;
    return setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &optval, 
        sizeof(optval));
}

int Socket::setReuseAddr(int sockfd) {
    int optval = 1;
    return setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &optval, 
        sizeof(optval));
}

int Socket::setReusePort(int sockfd) {
    int optval = 1;
    return setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &optval, 
        sizeof(optval));
}

int Socket::setRecvBufSize(int sockfd, int size) {
    return setsockopt(sockfd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
}

int Socket::setSendBufSize(int sockfd, int size) {
    return setsockopt(sockfd, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
}