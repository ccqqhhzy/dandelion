// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <unistd.h>
#include <stdlib.h>

#include "stack_expansion.h"
#include "scheduler.h"


using namespace dandelion;

struct sigaction StackExpansion::original_handler_;

StackExpansion::StackExpansion() {
    long page_size = ::sysconf(_SC_PAGE_SIZE);
    page_size_ = page_size > 0 ? page_size : 4096;

    // Install an alternate signal stack that is employed 
    // by a handler for the SIGSEGV signal.
    // Reason: can't use the stack of current thread which raise SIGSEGV,
    // because its stack maybe broken.
    setupSignalStack();

    // Register signal handler for SIGSEGV
    struct sigaction new_handler;
    new_handler.sa_sigaction = sigSegvHandler;
    sigemptyset(&new_handler.sa_mask);
    new_handler.sa_flags = SA_SIGINFO | SA_ONSTACK;
    
    if (sigaction(SIGSEGV, &new_handler, &original_handler_) == -1) {
        ::exit(EXIT_FAILURE);
    }
}

void StackExpansion::setupSignalStack() {
    signal_stack_ = std::make_unique<char[]>(SIGSTKSZ);
    assert(signal_stack_);

    stack_t ss;
    ss.ss_sp = signal_stack_.get();
    ss.ss_flags = 0;
    ss.ss_size = SIGSTKSZ;

    int ret = sigaltstack(&ss, nullptr);
    assert(ret == 0);
    (void)ret;
}

void StackExpansion::sigSegvHandler(int signo, siginfo_t* si, void* ucontext) {
    do {
        auto scheduler = Scheduler::getLocalSchedulerAsyncSignalSafe();
        if (!scheduler) {
            break; // goto default handler
        }

        auto current_co = scheduler->getCurrentCoroutine();
        if (!current_co) {
            break; // goto default handler
        }

        void* fault_addr = si->si_addr;
        
        if (current_co->isStackOverflow(fault_addr)) {
            ucontext_t* uc = static_cast<ucontext_t*>(ucontext);

            saveStackContext(current_co, uc);

            current_co->growStack(uc);

            return;
        }
    } while (false);

    // default handler
    if (original_handler_.sa_flags & SA_SIGINFO) {
        if (original_handler_.sa_sigaction) {
            original_handler_.sa_sigaction(signo, si, ucontext);
        }
    } else {
        if (original_handler_.sa_handler && 
            original_handler_.sa_handler != SIG_DFL && 
            original_handler_.sa_handler != SIG_IGN) {
            original_handler_.sa_handler(signo);
        } else {
            signal(signo, SIG_DFL);
            raise(signo);
        }
    }
    return;
}

void StackExpansion::saveStackContext(CoroutinePtr co, ucontext_t* ucontext) {
#if defined(__x86_64__)
    co->context_.rbp = ucontext->uc_mcontext.gregs[REG_RBP];
    co->context_.rsp = ucontext->uc_mcontext.gregs[REG_RSP];
#elif defined(__i386__)
    co->context_.ebp = ucontext->uc_mcontext.gregs[REG_EBP];
    co->context_.esp = ucontext->uc_mcontext.gregs[REG_ESP];
#endif
}

size_t StackExpansion::getPageSize() {
    return page_size_;
}