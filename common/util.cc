// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <string.h>
#include "util.h"
#include "common/log.h"

using namespace dandelion;

int Util::setFdFlag(int fd, int flags) {
    int oldflag = fcntl(fd, F_GETFL);

    if (-1 == oldflag)
        return -1;

    int newflag = oldflag | flags; // or oldflag |= flags;

    return fcntl(fd, F_SETFL, newflag);
}

int Util::clearFdFlag(int fd, int flags) {
    int oldflag = fcntl(fd, F_GETFL);

    if (-1 == oldflag)
        return -1;

    int newflag = oldflag & ~flags; // or oldflag &= ~flags;

    return fcntl(fd, F_SETFL, newflag);
}

sighandler_t Util::registerSignal(int signo, sighandler_t func, 
                                  bool is_restart) {
    struct sigaction newsig, oldsig;

    sigemptyset(&newsig.sa_mask);
    //sigaddset(&newsig.sa_mask, signo); //set block mask
    newsig.sa_handler = func;
    newsig.sa_flags = 0;

    if (is_restart) {
#ifdef SA_RESTART    
        newsig.sa_flags |= SA_RESTART;
#endif
    }
        
    if (-1 == sigaction(signo, &newsig, &oldsig)) {
        LOG_ERROR("sigaction failed, error:{}", strerror(errno));
        return SIG_ERR;
    }
        
    return oldsig.sa_handler;
}

void Util::forceFpuInit() {
    // 直接设置默认值，避免fpu在不同线程存在竞态条件导致load/store错误
    unsigned int default_mxcsr = kDefaultMxcsr;
    unsigned short default_fpu_cw = kDefaultFpuCw;
    
    asm volatile (
        "ldmxcsr %0\n\t"
        "fldcw %1"
        : 
        : "m" (default_mxcsr), "m" (default_fpu_cw)
    );
}
