// SPDX-License-Identifier: GPL-2.0-or-later
// On Windows (MinGW, COFF) these are SysV-convention functions in a Win64 process: d1_common_stub and
// d1_hle_trace_entry are called by the game and call d1_unimpl / d1_hle_note, which are declared
// sysv_abi in loader.c, and d1_call_guest is declared sysv_abi in d1.h. So every register
// convention in this file is SysV on both sides, and gcc handles the Win64 callers' rsi, rdi and
// xmm6-15 around each call into it. No shadow space is needed: nothing here calls a Win64 function.
#ifdef _WIN32
#define FUNC_TYPE(n) .def n; .scl 2; .type 32; .endef
#define FUNC_SIZE(n)
#else
#define FUNC_TYPE(n) .type n, @function
#define FUNC_SIZE(n) .size n, .-n
#endif
// Common target of the per-import trampolines. r11 = stub index.
// Calls d1_unimpl(index, guest arg0, return address) on an aligned stack and returns its value.
    .text
    .globl d1_common_stub
    FUNC_TYPE(d1_common_stub)
d1_common_stub:
    push %rbp
    mov %rsp, %rbp
    push %rdi
    push %rsi
    push %rdx
    push %rcx
    push %r8
    push %r9
    and $-16, %rsp
    mov %rdi, %rsi
    mov %r11, %rdi
    mov 8(%rbp), %rdx
    call d1_unimpl
    lea -48(%rbp), %rsp
    pop %r9
    pop %r8
    pop %rcx
    pop %rdx
    pop %rsi
    pop %rdi
    leave
    ret
    FUNC_SIZE(d1_common_stub)

// u64 d1_call_guest(void* fn, u64 a0, u64 a1, u64 a2)
// Calls a guest function with rbp pointing at a terminal frame {0, 0}, the way the PS4 kernel
// starts threads. The game walks frame pointers for call stacks and stops at a zero return
// address; without this it would walk into our host frames and dereference null.
    .text
    .globl d1_call_guest
    FUNC_TYPE(d1_call_guest)
d1_call_guest:
    push %rbp
    push %rbx
    mov %rsp, %rbx
    sub $16, %rsp
    movq $0, (%rsp)
    movq $0, 8(%rsp)
    mov %rsp, %rbp
    and $-16, %rsp
    mov %rdi, %rax
    mov %rsi, %rdi
    mov %rdx, %rsi
    mov %rcx, %rdx
    call *%rax
    mov %rbx, %rsp
    pop %rbx
    pop %rbp
    ret
    FUNC_SIZE(d1_call_guest)

// Entry of the D1_HLE_TRACE trampolines. r11 = HLE index. Notes the call (d1_hle_note), then
// jumps to the real function with every argument register (and al, for varargs) as it was.
    .text
    .globl d1_hle_trace_entry
    FUNC_TYPE(d1_hle_trace_entry)
d1_hle_trace_entry:
    push %rbp
    mov %rsp, %rbp
    push %rdi
    push %rsi
    push %rdx
    push %rcx
    push %r8
    push %r9
    push %rax
    push %r11
    sub $128, %rsp
    movdqu %xmm0, 0(%rsp)
    movdqu %xmm1, 16(%rsp)
    movdqu %xmm2, 32(%rsp)
    movdqu %xmm3, 48(%rsp)
    movdqu %xmm4, 64(%rsp)
    movdqu %xmm5, 80(%rsp)
    movdqu %xmm6, 96(%rsp)
    movdqu %xmm7, 112(%rsp)
    and $-16, %rsp
    mov %r11, %rdi
    mov 8(%rbp), %rsi
    call d1_hle_note
    lea -192(%rbp), %rsp
    movdqu 0(%rsp), %xmm0
    movdqu 16(%rsp), %xmm1
    movdqu 32(%rsp), %xmm2
    movdqu 48(%rsp), %xmm3
    movdqu 64(%rsp), %xmm4
    movdqu 80(%rsp), %xmm5
    movdqu 96(%rsp), %xmm6
    movdqu 112(%rsp), %xmm7
    add $128, %rsp
    pop %r11
    pop %rax
    pop %r9
    pop %r8
    pop %rcx
    pop %rdx
    pop %rsi
    pop %rdi
    pop %rbp
    lea g_hle_trace_target(%rip), %r10
    mov (%r10,%r11,8), %r10
    jmp *%r10
    FUNC_SIZE(d1_hle_trace_entry)
#ifndef _WIN32
    .section .note.GNU-stack,"",@progbits
#endif
