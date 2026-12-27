/* Stack probe. LLVM's compiler-rt version has no unwind records, so on real
 * Windows an overflow inside the probe cannot be dispatched to any handler. */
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
