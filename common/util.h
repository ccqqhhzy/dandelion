// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __UTIL_H__ 
#define __UTIL_H__

#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
# include <cstdint>
#include <functional>


namespace dandelion {

// fpu 初始值
constexpr uint32_t kDefaultFpuCw = 0x037F;
constexpr uint32_t kDefaultMxcsr = 0x1F80;

typedef void (*SigFunc)(int);

class Util {
public:
    static sighandler_t registerSignal(int signo, sighandler_t func,
                                       bool is_restart = false);
    // set flags, eg: setFdFlag(sockfd, O_NONBLOCK);
    static int setFdFlag(int fd, int flags);

    // clear flags, eg: clr_fl(sockfd, O_NONBLOCK);
    static int clearFdFlag(int fd, int flags);

    // 浮点运算初始化
    static void forceFpuInit();
};

} // namespace dandelion

#endif /*__UTIL_H__*/
