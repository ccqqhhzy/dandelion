
// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

.globl my_swap
.globl save_stack_env

// void my_swap(StackEnv *from, StackEnv *to)

.type   my_swap, @function
my_swap:
#if defined(__x86_64__)
    // save 'from' env

    // 先保存FPU状态
    // 在修改任何其他状态之前，先保存FPU，确保捕获的是当前最准确的状态
#ifdef OPT_FPU_MXCSR
    // 保存 MXCSR (32位)
    stmxcsr 96(%rdi)
    // 保存 FPU 控制字 (16位，但存储为32位)
    fnstcw 100(%rdi)
#endif

    // 此处rsp值是caller rsp - 8
    leaq 8(%rsp), %rax
    movq %rax, 8(%rdi)
    // get caller rip (next rip after 'callq  0x???? <my_swap>')
    movq (%rsp), %rax
    movq %rax, 16(%rdi)
    movq %rbp, (%rdi) 
    movq %rbx, 24(%rdi)
    movq %rdi, 32(%rdi)
    movq %rsi, 40(%rdi)
    movq %rdx, 48(%rdi)
    movq %rcx, 56(%rdi)
    movq %r12, 64(%rdi)
    movq %r13, 72(%rdi)
    movq %r14, 80(%rdi)
    movq %r15, 88(%rdi)

    xorq %rax, %rax

    // load 'to' env

    // 先恢复通用寄存器（除了rsp）
    movq (%rsi), %rbp
    movq 24(%rsi), %rbx  
    movq 32(%rsi), %rdi  
    movq 48(%rsi), %rdx
    movq 56(%rsi), %rcx
    movq 64(%rsi), %r12
    movq 72(%rsi), %r13
    movq 80(%rsi), %r14
    movq 88(%rsi), %r15

    // 在切换栈前恢复FPU状态
#ifdef OPT_FPU_MXCSR
    // 恢复 MXCSR
    ldmxcsr 96(%rsi)
    // 恢复 FPU 控制字
    fldcw 100(%rsi)
#endif

    // 最后恢复栈指针(设置rsp)和指令指针(设置rip)
    movq 8(%rsi), %rsp
    movq 16(%rsi), %r9
    movq 40(%rsi), %rsi
    jmp *%r9

#elif defined(__i386__)
    // 备注1：%eax = from and mov %eax, (%esp), %edx = to and mov %edx, 4(%esp) before call swap

    //callee 
    // push %ebp 
    // mov %esp, %ebp
    // sub 0x4, %esp
    
    // 第1个参数from的地址(根据 备注1 + "sub 0x4, %esp" 得知)
    movl 4(%esp), %eax

    // (%esp) 是 caller的next pc （next eip）即ret addr。保存esp即可获取[esp]
    //movl (%esp), (%eax)

    movl %ebp, (%eax)
    movl %esp, 4(%eax)
    movl %ebx, 12(%eax)
    movl %edi, 16(%eax)
    movl %esi, 20(%eax)

    // 第2个参数to的地址(根据 备注1 + "sub 0x4, %esp" 得知)
    movl 8(%esp), %eax

    movl 20(%eax), %esi
    movl 16(%eax), %edi
    movl 12(%eax), %ebx
    movl (%eax),   %ebp
    movl 4(%eax),  %esp

    ret
#endif

// void save_stack_env(StackEnv* from)
.type   save_stack_env, @function
save_stack_env:
#if defined(__x86_64__)
    leaq 8(%rsp), %rax
    movq %rax, 8(%rdi)
    movq (%rsp), %rax
    movq %rax, 16(%rdi)
    movq %rbp, (%rdi) 
    movq %rbx, 24(%rdi)
    movq %rdi, 32(%rdi)
    movq %rsi, 40(%rdi)
    movq %rdx, 48(%rdi)
    movq %rcx, 56(%rdi)
    movq %r12, 64(%rdi)
    movq %r13, 72(%rdi)
    movq %r14, 80(%rdi)
    movq %r15, 88(%rdi)

    xorq %rax, %rax

#elif defined(__i386__)
    movl 4(%esp), %eax
    movl %ebp, (%eax)
    movl %esp, 4(%eax)
    movl %ebx, 12(%eax)
    movl %edi, 16(%eax)
    movl %esi, 20(%eax)

    ret
#endif
