// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __SOCKET_H__
#define __SOCKET_H__

#include <string>

namespace dandelion {


class Socket {
public:
    static int setNonBlocking(int sockfd);

    static int setNoDelay(int sockfd);

    static int setReuseAddr(int sockfd);

    static int setReusePort(int sockfd);

    static int setRecvBufSize(int sockfd, int size);

    static int setSendBufSize(int sockfd, int size);
};

} // namespace dandelion
#endif // __SOCKET_H__