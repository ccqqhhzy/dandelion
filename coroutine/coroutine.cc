// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <cassert>
#include <cstring>
#include <sys/mman.h>
#include <system_error>
#include <chrono>
#include <algorithm>

#include "coroutine.h"
#include "scheduler.h"
#include "stack_expansion.h"
#include "common/util.h"


using namespace dandelion;

static uint64_t getCurrentTimeMs() {
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();
}

void StackHistory::record(size_t peak) {
    samples[current_idx] = peak;
    current_idx = (current_idx + 1) % WINDOW_SIZE;
    if (sample_count < WINDOW_SIZE) {
        sample_count++;
    }
    
    if (peak > overall_max_peak) {
        overall_max_peak = peak;
    }
    last_run_peak = peak;

    last_run_time = getCurrentTimeMs();
}

size_t StackHistory::getQuantilePeak() const {
    if (sample_count == 0) return 0;
    
    size_t temp[WINDOW_SIZE] = {0};
    std::copy(samples, samples + sample_count, temp);

    std::sort(temp, temp + sample_count);

    size_t idx = std::min(QUANTILE, sample_count - 1);
    return temp[idx];
}

uint64_t StackHistory::getIdleTime(uint64_t now_ms) const { 
    return now_ms - last_run_time;
}

Coroutine::Coroutine(uint32_t sacksize)
    : func_(nullptr),
      status_(CoStatus::Finished),
      stack_(nullptr),
      stack_size_(sacksize),
      is_main_(false),
      suspended_ready_time_(0) {
    memset(&context_, 0, sizeof(context_));

    // 设置默认FPU状态
#ifdef OPT_FPU_MXCSR
    context_.cxr = kDefaultMxcsr;
    context_.fpu = kDefaultFpuCw;
#endif

    stack_ = (uint8_t*)mmap(nullptr, stack_size_, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (stack_ == MAP_FAILED) {
        throw std::system_error(errno, std::system_category(),
            "mmap error, failed to allocate coroutine stack");
    }

#ifdef ENABLE_VALGRIND
    VALGRIND_STACK_REGISTER(stack, stack + stack_size_);
#endif

    // [stack, stack + page_size) cannot be accessed at all,
    // the kernel generates a  SIGSEGV  signal
    page_size_ = StackExpansion::getInstance().getPageSize();
    assert(stack_size_ > page_size_);

    if (mprotect(stack_, page_size_, PROT_NONE) == -1) {
        int err = errno;
        munmap(stack_, stack_size_);
        throw std::system_error(err, std::system_category(),
            " mprotect failed to set guard page,errno:" 
            + std::to_string(err) + "\n");
    }

    stack_guard_start_ = stack_;
    stack_guard_end_ = stack_ + page_size_;
}

Coroutine::~Coroutine() { 
    if (stack_ && stack_ != MAP_FAILED) {
#ifdef ENABLE_VALGRIND
        VALGRIND_STACK_DEREGISTER(stack_);
#endif
        munmap(stack_, stack_size_);
        stack_ = nullptr;
    }
}

void Coroutine::reset() {
    tryShrinkStack();

    name_ = "";
    func_ = nullptr;
    status_ = CoStatus::Finished;

    memset(&context_, 0, sizeof(context_));
    memset(stack_ + page_size_, 0, stack_size_ - page_size_);

    // 设置默认FPU状态
#ifdef OPT_FPU_MXCSR
    context_.cxr = kDefaultMxcsr;
    context_.fpu = kDefaultFpuCw;
#endif

    is_main_ = false;

    if (scheduler_) {
        scheduler_->broadcast(&cond_);
    }

    weak_self_.reset();

    cond_.reset();
    scheduler_.reset();
}

void Coroutine::setName(const std::string& name) { 
    this->name_ = name;
}

void Coroutine::setFunc(CoFunc func) { 
    this->func_ = func;
}

void Coroutine::setIsMain(bool ismain) { 
    this->is_main_ = ismain;
}

void Coroutine::setStatus(CoStatus status) { 
    this->status_ = status;
}

void Coroutine::setScheduler(std::shared_ptr<Scheduler> scheduler) { 
    this->scheduler_ = scheduler;
}

void Coroutine::setWeakSelf(const CoroutinePtr& self) {
    weak_self_ = self;
}

bool Coroutine::isStackOverflow(void* fault_addr) {
    /*
    1.stack layout:
    +----------------+  <-- stack_base         (hi: co->stack + stack_size)
    | effective zone |
    +----------------+  <-- stack_guard_end    (lo: co->stack + page_size)
    | guard page     |
    +----------------+  <-- stack_guard_start  (co->stack)
    | unknown zone   |
    +----------------+

    2.触发栈扩展场景
    (1)自高地址向低地址触发：
      常见场景，迭代调用函数
    (2)自低地址向高地址触发：
      极端场景，局部变量定义一个很大的数组，
      例如：协程的stack size是64k
      char tmp[128*1024]; for (int i = 0; i < sizeof(tmp); ++i) tmp[i] = '\0';

    只考虑常见的第1中场景的栈扩展，第2种场景采用预防性扩展来避免
    */

    return (fault_addr >= static_cast<void*>(stack_guard_start_)
        && fault_addr < static_cast<void*>(stack_guard_end_));
}

void Coroutine::checkStackUsage() {
    uint8_t* stack_base = stack_ + stack_size_;
    uint8_t* stack_bottom = stack_guard_end_;
    
#if defined(__x86_64__)
    uint8_t* current_rsp = reinterpret_cast<uint8_t*>(context_.rsp);
#elif defined(__i386__)
    uint8_t* current_rsp = reinterpret_cast<uint8_t*>(context_.esp);
#endif

    if (current_rsp < stack_bottom || current_rsp >= stack_base) {
        return;
    }

    uintptr_t used_size = stack_base - current_rsp;

    if (used_size > static_cast<uintptr_t>(stack_size_ * 0.8)) {
        preemptiveGrowStack();
    }
}

StackErrorCode Coroutine::preemptiveGrowStack() {
    if (stack_size_ >= kCoMaxStackSize) {
        return StackErrorCode::MAX_SIZE_REACHED;
    }

    // create new stack
    uint32_t new_stack_size = stack_size_ * 2;
    uint8_t* new_stack = (uint8_t*)mmap(nullptr, new_stack_size, 
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (new_stack == MAP_FAILED) {
        return StackErrorCode::ALLOCATION_FAILED;
    }
    
    // heap grow from low to high, stack grow from high to low,
    // so we need to copy stack from high to low
    uint8_t* old_stack_start = stack_guard_end_;
    size_t old_stack_valid_size = stack_size_ - page_size_;
    uint8_t* new_stack_start = new_stack + new_stack_size 
        - old_stack_valid_size;
    memcpy(new_stack_start, old_stack_start, old_stack_valid_size);

    uint8_t* old_stack_bottom = stack_;
    uint8_t* old_stack_top = stack_ + stack_size_;
    uint8_t* new_stack_top = new_stack + new_stack_size;

    relocatePointerInStack(reinterpret_cast<uintptr_t>(new_stack_start), 
                           reinterpret_cast<uintptr_t>(new_stack_top),
                           reinterpret_cast<uintptr_t>(old_stack_start), 
                           reinterpret_cast<uintptr_t>(old_stack_top));

    relocatePointerInContext(reinterpret_cast<uintptr_t>(new_stack_top),
                             reinterpret_cast<uintptr_t>(old_stack_bottom), 
                             reinterpret_cast<uintptr_t>(old_stack_top));

#ifdef ENABLE_VALGRIND
    VALGRIND_STACK_DEREGISTER(stack_);
    VALGRIND_STACK_REGISTER(new_stack, new_stack + new_stack_size);
#endif

    stack_history_.record(stack_size_);

    munmap(stack_, stack_size_);
    stack_ = new_stack;
    stack_size_ = new_stack_size;

    page_size_ = StackExpansion::getInstance().getPageSize();
    assert(stack_size_ > page_size_);

    if (mprotect(stack_, page_size_, PROT_NONE) == -1) {
        return StackErrorCode::PROTECTION_FAILED;
    }

    stack_guard_start_ = stack_;
    stack_guard_end_ = stack_ + page_size_;

    return StackErrorCode::SUCCESS;
}

StackErrorCode Coroutine::growStack(ucontext_t* ucontext) {
    if (stack_size_ >= kCoMaxStackSize) {
        return StackErrorCode::MAX_SIZE_REACHED;
    }

    // create new stack
    uint32_t new_stack_size = stack_size_ * 2;
    uint8_t* new_stack = (uint8_t*)mmap(nullptr, new_stack_size, 
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (new_stack == MAP_FAILED) {
        return StackErrorCode::ALLOCATION_FAILED;
    }
    
    // heap grow from low to high, stack grow from high to low,
    // so we need to copy stack from high to low
    uint8_t* old_stack_start = stack_guard_end_;
    size_t old_stack_valid_size = stack_size_ - page_size_;
    uint8_t* new_stack_start = new_stack + new_stack_size 
        - old_stack_valid_size;
    memcpy(new_stack_start, old_stack_start, old_stack_valid_size);

    uint8_t* old_stack_bottom = stack_;
    uint8_t* old_stack_top = stack_ + stack_size_;
    uint8_t* new_stack_top = new_stack + new_stack_size;

    relocatePointerInStack(reinterpret_cast<uintptr_t>(new_stack_start), 
                           reinterpret_cast<uintptr_t>(new_stack_top),
                           reinterpret_cast<uintptr_t>(old_stack_start), 
                           reinterpret_cast<uintptr_t>(old_stack_top));

    relocatePointerInRegister(ucontext,
                              reinterpret_cast<uintptr_t>(new_stack_top),
                              reinterpret_cast<uintptr_t>(old_stack_bottom), 
                              reinterpret_cast<uintptr_t>(old_stack_top));

    relocatePointerInContext(reinterpret_cast<uintptr_t>(new_stack_top),
                             reinterpret_cast<uintptr_t>(old_stack_bottom), 
                             reinterpret_cast<uintptr_t>(old_stack_top));

#ifdef ENABLE_VALGRIND
    VALGRIND_STACK_DEREGISTER(stack_);
    VALGRIND_STACK_REGISTER(new_stack, new_stack + new_stack_size);
#endif

    stack_history_.record(stack_size_);

    munmap(stack_, stack_size_);
    stack_ = new_stack;
    stack_size_ = new_stack_size;

    page_size_ = StackExpansion::getInstance().getPageSize();
    assert(stack_size_ > page_size_);

    if (mprotect(stack_, page_size_, PROT_NONE) == -1) {
        return StackErrorCode::PROTECTION_FAILED;
    }

    stack_guard_start_ = stack_;
    stack_guard_end_ = stack_ + page_size_;

    return StackErrorCode::SUCCESS;
}

void Coroutine::relocatePointerInStack(uintptr_t new_stack_start,
                                       uintptr_t new_stack_top,
                                       uintptr_t old_stack_start, 
                                       uintptr_t old_stack_top) {
    // traverse the new stack (copied old stack portion) 
    // in machine word increments
    for (uintptr_t scan_addr = new_stack_start; scan_addr < new_stack_top;
         scan_addr += sizeof(void*)) {
        uintptr_t potential_ptr = *(uintptr_t*)scan_addr;

        // local at effective zone of old stack 
        // range: [stack + guard_page, stack + stack_size)
        if (potential_ptr >= old_stack_start && potential_ptr < old_stack_top) {
            uintptr_t offset_in_old_stack = old_stack_top - potential_ptr;
            uintptr_t new_pointer_value = new_stack_top - offset_in_old_stack;
            *(uintptr_t*)scan_addr = new_pointer_value;
        }
    }
}

void Coroutine::relocatePointerInRegister(ucontext_t* ucontext,
                                          uintptr_t new_stack_top,
                                          uintptr_t old_stack_bottom, 
                                          uintptr_t old_stack_top) {
    greg_t* regs = ucontext->uc_mcontext.gregs;

#if defined(__x86_64__)
    // update rsp
    uintptr_t old_rsp = (uintptr_t)ucontext->uc_mcontext.gregs[REG_RSP];
    if (old_rsp >= old_stack_bottom && old_rsp < old_stack_top) {
        uintptr_t offset = old_stack_top - old_rsp;
        uintptr_t new_rsp = new_stack_top - offset;
        regs[REG_RSP] = (greg_t)new_rsp;
    }

    // update rbp
    uintptr_t old_rbp = (uintptr_t)ucontext->uc_mcontext.gregs[REG_RBP];
    if (old_rbp >= old_stack_bottom && old_rbp < old_stack_top) {
        uintptr_t offset = old_stack_top - old_rbp;
        uintptr_t new_rbp = new_stack_top - offset;
        regs[REG_RBP] = (greg_t)new_rbp;
    }

#elif defined(__i386__)
    // update rsp
    uintptr_t old_rsp = (uintptr_t)ucontext->uc_mcontext.gregs[REG_ESP];
    if (old_rsp >= old_stack_bottom && old_rsp < old_stack_top) {
        uintptr_t offset = old_stack_top - old_rsp;
        uintptr_t new_rsp = new_stack_top - offset;
        regs[REG_ESP] = (greg_t)new_rsp;
    }

    // update rbp
    uintptr_t old_rbp = (uintptr_t)ucontext->uc_mcontext.gregs[REG_EBP];
    if (old_rbp >= old_stack_bottom && old_rbp < old_stack_top) {
        uintptr_t offset = old_stack_top - old_rbp;
        uintptr_t new_rbp = new_stack_top - offset;
        regs[REG_EBP] = (greg_t)new_rbp;
    }

#endif

    // check all NGGER
    for (int i = 0; i < NGREG; i++) {
        uintptr_t reg_val = (uintptr_t)regs[i];
        // local at old stack
        // range: [stack, stack + stack_size)
        if (reg_val >= old_stack_bottom && reg_val < old_stack_top) {
            uintptr_t offset = old_stack_top - reg_val;
            uintptr_t new_addr = new_stack_top - offset;
            regs[i] = (greg_t)new_addr;
        }
    }
}

void Coroutine::relocatePointerInContext(uintptr_t new_stack_top,
                                         uintptr_t old_stack_bottom, 
                                         uintptr_t old_stack_top) {
#if defined(__x86_64__)
    if (context_.rsp >= old_stack_bottom && context_.rsp < old_stack_top) {
        uintptr_t offset = old_stack_top - context_.rsp;
        context_.rsp = (uint64_t)(new_stack_top - offset);
    }

    if (context_.rbp >= old_stack_bottom && context_.rbp < old_stack_top) {
        uintptr_t offset = old_stack_top - context_.rbp;
        context_.rbp = (uint64_t)(new_stack_top - offset);
    }
    
#elif defined(__i386__)
    if (context_.esp >= old_stack_bottom && context_.esp < old_stack_top) {
        uintptr_t offset = old_stack_top - context_.esp;
        context_.esp = (uint32_t)(new_stack_top - offset);
    }

    if (context_.ebp >= old_stack_bottom && context_.ebp < old_stack_top) {
        uintptr_t offset = old_stack_top - context_.ebp;
        context_.ebp = (uint32_t)(new_stack_top - offset);
    }

#endif
}

void Coroutine::recordRealtimeStackUsage() {
    uint8_t* current_sp = nullptr;
#if defined(__x86_64__)
    asm volatile ("movq %%rsp, %0" : "=r"(current_sp));
#elif defined(__i386__)
    asm volatile ("movl %%esp, %0" : "=r"(current_sp));
#endif

    if (!stack_ || !current_sp) return;

    uint8_t* stack_base = stack_ + stack_size_;
    uint8_t* stack_bottom = stack_ + page_size_;

    if (current_sp < stack_bottom || current_sp > stack_base) {
        return; 
    }

    size_t usage = stack_base - current_sp;

    stack_history_.record(usage);
}

void Coroutine::tryShrinkStack() {
    uint64_t now_ms = getCurrentTimeMs();
    if (shouldShrinkStack(now_ms)) {
        shrinkStack();
    }
}

bool Coroutine::shouldShrinkStack(uint64_t now_ms) {
    // If stack size is close to default size, no need to shrink
    if (stack_size_ <= kCoStackSize * 2) {
        return false;
    }

    size_t quantile_peak = stack_history_.getQuantilePeak();
    uint64_t idle_time_ms = stack_history_.getIdleTime(now_ms);

    // strategy A: short term task or new coroutine
    if (stack_history_.sample_count < StackHistory::QUANTILE) {
        if (idle_time_ms > 2000 && stack_size_ > quantile_peak * 2) {
            return true;
        }
        return false;
    }

    // strategy B: resident coroutine (many samples)
    bool is_wasteful = (stack_size_ > quantile_peak * 4);
    bool is_idle_enough = (idle_time_ms > 20000); // 20 seconds

    bool is_little_wasteful = (stack_size_ > quantile_peak * 1.5);
    bool is_very_idle = (idle_time_ms > 300000); // 5 minutes
    
    if ((is_wasteful && is_idle_enough) || 
        (is_little_wasteful && is_very_idle)) {
        return true;
    }

    return false;
}

bool Coroutine::shrinkStack() {
    if (stack_size_ < 2 * kCoStackSize) {
        return false;
    }

    /*
    stack layout:
    +----------------+  <-- stack_base         (hi: co->stack + stack_size)
    | effective zone |
    |                |
    |                |\
    |                | \
    |                |  shrink_size            (stack_size - kCoStackSize)
    |                | /
    |                |/
    +----------------+  <-- stack_guard_end    (lo: co->stack + page_size)
    | guard page     |
    +----------------+  <-- stack_guard_start  (co->stack)
    | unknown zone   |
    +----------------+
    */

    void* shrink_start = stack_guard_end_;
    size_t shrink_size = stack_size_ - kCoStackSize;

    if (madvise(shrink_start, shrink_size, MADV_DONTNEED) == 0) {
        return true;
    }

    return false;
}