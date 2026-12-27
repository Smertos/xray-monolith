/* Stack probe from compiler-rt/lib/builtins/x86_64/chkstk.S.
 * Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
 * See https://llvm.org/LICENSE.txt for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Changed for xray-monolith: the unwind directives. Without them, real Windows
 * cannot dispatch an overflow inside the probe to any handler. */
    .text
    .globl ___chkstk_ms
    .seh_proc ___chkstk_ms
___chkstk_ms:
    pushq %rcx
    .seh_stackalloc 8
    pushq %rax
    .seh_stackalloc 8
    .seh_endprologue
    cmpq $0x1000,%rax
    leaq 24(%rsp),%rcx
    jb 1f
2:  subq $0x1000,%rcx
    testq %rcx,(%rcx)
    subq $0x1000,%rax
    cmpq $0x1000,%rax
    ja 2b
1:  subq %rax,%rcx
    testq %rcx,(%rcx)
    popq %rax
    popq %rcx
    retq
    .seh_endproc
