// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __STACK_EXPANSION_H__
#define __STACK_EXPANSION_H__ 

#include <signal.h>
#include <memory>
#include "coroutine.h"

namespace dandelion { 

class StackExpansion { 
public:
    static StackExpansion& getInstance() {
        static StackExpansion instance;
        return instance;
    }

    size_t getPageSize();

    // SIGSEGV handler
    static void sigSegvHandler(int signo, siginfo_t* si, void* ucontext);

private:
    StackExpansion();
    StackExpansion(const StackExpansion&) = delete;

    void setupSignalStack();

    static void saveStackContext(CoroutinePtr co, ucontext_t* ucontext);

    size_t page_size_;
    static struct sigaction original_handler_;
    std::unique_ptr<char[]> signal_stack_;
};

} // namespace dandelion

#endif // __STACK_EXPANSION_H__