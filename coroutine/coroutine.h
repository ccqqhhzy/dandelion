// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __COROUTINE_H__   
#define __COROUTINE_H__

#include <stdint.h>
#include <functional>
#include <queue>
#include <string>
#include <memory>
#include <ucontext.h>

#ifdef ENABLE_VALGRIND
#include <valgrind/valgrind.h>
#endif


namespace dandelion {

/**
 * x86_64
 * callee register
 *  %rbp,%rbx,%rsi,%rdi(%ebp,%ebx,%esi,%edi) must contain contents from time of call
 * 
 * caller-saved:
 * The registers RAX, RCX, RDX, R8, R9, R10, R11 are considered volatile. 
 * callee-saved:
 * The registers RBX, RBP, RDI, RSI, RSP, R12, R13, R14, and R15 are considered nonvolatile.
 * 
 * note: 
 *  1.you can't read (E|R)IP because there's no x86(/64) instruction to read it directly.
 *    The only way to "read" it is to make a call with the CALL instruction.
 *    —— can't use MOV, but available to LEA (RIP) 
 * 
 * x86_32
 *  The callee-saved registers are EBX, EDI and ESI (ESP and EBP will also be preserved by the call convention, 
 *  but need not be pushed on the stack during this step).
 * 
 * 
 * 浮点运算相关
      mxcsr & fpu:
        fnstcw *m2byte
            Store FPU control word to m2byte without checking for 
            pending unmasked floating-point exceptions
        fldcw m2byte
            Load FPU control word from m2byte
        stmxcsr m32
            Store contents of MXCSR register to m32
        ldmxcsr m32
            Load MXCSR register from m32
*/

/**
 * calling convention
 * x86_64 
 * ----------------------------------------------------------------
 * |      Argument Type             |        Registers           |
 * ----------------------------------------------------------------
 * | Integer/Pointer Arguments 1-6  | RDI, RSI, RDX, RCX, R8, R9 |
 * | Floating Point Arguments 1-8   | XMM0 - XMM7                |
 * | Excess Arguments               | Stack                      |
 * | Static chain pointer           | R10                        |
 * ----------------------------------------------------------------
 * 
 * x86_32
 * 
 *   #;callee 
 *   #;   push %ebp 
 *   #;   mov %esp, %ebp
 *   #;   sub 0x4, %esp
 * 
 * |--------------------|
 * | parameter n        | 
 * |--------------------|
 * | parameter2         | 
 * |--------------------|
 * | parameter1         | 
 * |--------------------|
 * |(return address)    | 
 * |--------------------|
 * |(saved value of ebp)| 
 * |--------------------|
 * | local var1         | 
 * |--------------------|
 * 
*/
struct StackEnv {
#if defined(__x86_64__) 
    uint64_t rbp; // frame base pointer             buf[0]
    uint64_t rsp; // stack pointer                  buf[8]
    uint64_t rip; // instruction pointer            buf[16]
    uint64_t rbx; // load/storage data              buf[24]
    uint64_t rdi; // des index                      buf[32]
    uint64_t rsi; // src index                      buf[40]
    uint64_t rdx; // 2nd return register, 3rd arg   buf[48]
    uint64_t rcx; // 4th arg                        buf[56]
    uint64_t r12; //                                buf[64]
    uint64_t r13; //                                buf[72]
    uint64_t r14; //                                buf[80]
    uint64_t r15; //                                buf[88]
#ifdef OPT_FPU_MXCSR
    uint32_t cxr; // mxcsr control and status reg   buf[96]
    uint32_t fpu; // fpu control word               buf[100]
#endif

#elif defined(__i386__)
    uint32_t ebp; // frame base pointer             buf[0]
    uint32_t esp; // stack pointer                  buf[4]
    uint32_t ret; //                                buf[8]
    uint32_t ebx; //                                buf[12]
    uint32_t edi; //                                buf[16]
    uint32_t esi; //                                buf[20]
#endif
}__attribute__((aligned(16)));


constexpr uint32_t kCoStackSize = 16 * 1024;          // 16KB
constexpr uint32_t kCoMaxStackSize = 8 * 1024 * 1024; // 8M

enum class StackErrorCode {
    SUCCESS = 0,
    ALLOCATION_FAILED,
    MAX_SIZE_REACHED,
    PROTECTION_FAILED
};

enum class CoStatus {
    Ready,     
    Running,   
    Suspended, 
    Waiting,   
    Finished,
};


using CoFunc = std::function<void()>;
class Scheduler;
class StackExpansion;
struct Coroutine;

using CoroutinePtr = std::shared_ptr<Coroutine>;


struct CoCondition  {
    std::queue<CoroutinePtr> waiter;

    CoCondition() = default;
    ~CoCondition() {
        std::queue<CoroutinePtr> empty;
        waiter.swap(empty);
    }

    void reset() {
        std::queue<CoroutinePtr> empty;
        waiter.swap(empty);
    }
};


struct StackHistory {
    static constexpr size_t WINDOW_SIZE = 32;
    static constexpr size_t QUANTILE = 29;

    size_t samples[WINDOW_SIZE];
    size_t current_idx{0};
    size_t sample_count{0};
    
    size_t overall_max_peak{0};
    size_t last_run_peak{0};
    uint64_t last_run_time{0};
    
    void record(size_t peak);
    size_t getQuantilePeak() const;
    uint64_t getIdleTime(uint64_t now_ms) const;
};


class Coroutine {
public:
    explicit Coroutine(uint32_t sacksize = kCoStackSize);
    ~Coroutine();

    void setName(const std::string& name);
    void setFunc(CoFunc func);
    void setIsMain(bool ismain);
    void setStatus(CoStatus status);
    void setScheduler(std::shared_ptr<Scheduler> scheduler);
    void setWeakSelf(const CoroutinePtr& self);

    void reset();

    bool isStackOverflow(void* fault_addr);
    StackErrorCode growStack(ucontext_t* ucontext);
    void tryShrinkStack();

    friend class Scheduler;
    friend class StackExpansion;
private:
    void checkStackUsage();
    StackErrorCode preemptiveGrowStack();

    void relocatePointerInStack(uintptr_t new_stack_start,
                                uintptr_t new_stack_top,
                                uintptr_t old_stack_start, 
                                uintptr_t old_stack_top);

    void relocatePointerInRegister(ucontext_t* ucontext,
                                   uintptr_t new_stack_top,
                                   uintptr_t old_stack_bottom, 
                                   uintptr_t old_stack_top);

    void relocatePointerInContext(uintptr_t new_stack_top,
                                  uintptr_t old_stack_bottom, 
                                  uintptr_t old_stack_top);

    void recordRealtimeStackUsage();
    bool shouldShrinkStack(uint64_t now_ms);
    bool shrinkStack();


    std::string    name_;                 // 协程名称，方便调试
    CoFunc         func_;                 // 协程入口

    CoStatus       status_;               // 协程的状态
    StackEnv       context_;              // 寄存器现场

    uint8_t*       stack_;                // 协程的堆栈
    uint32_t       stack_size_;           // 协程的堆栈大小
    uint8_t*       stack_guard_start_;    // 协程的堆栈保护，起始位置
    uint8_t*       stack_guard_end_;      // 协程的堆栈保护，结束位置
    size_t         page_size_;

    StackHistory   stack_history_;
    
    bool           is_main_;               // true: main coroutine
    CoCondition    cond_;                  // 其他协程在等待当前协程
    std::shared_ptr<Scheduler> scheduler_;
    std::weak_ptr<Coroutine> weak_self_;   // 传给context，确保指针的生命周期

    uint64_t       suspended_ready_time_;  // 挂起后超时恢复成ready状态, ms
};

} // namespace dandelion
#endif // __COROUTINE_H__