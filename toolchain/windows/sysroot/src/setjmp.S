/* int xw_setjmp(jmp_buf) / void xw_longjmp(jmp_buf, int) for the Win64 ABI */
    .text
    .globl xw_setjmp
xw_setjmp:
    movq %rbx,0(%rcx); movq %rbp,8(%rcx); movq %rsi,16(%rcx); movq %rdi,24(%rcx)
    movq %r12,32(%rcx); movq %r13,40(%rcx); movq %r14,48(%rcx); movq %r15,56(%rcx)
    leaq 8(%rsp),%rax; movq %rax,64(%rcx); movq (%rsp),%rax; movq %rax,72(%rcx)
    stmxcsr 80(%rcx); fnstcw 84(%rcx)
    movaps %xmm6,96(%rcx); movaps %xmm7,112(%rcx); movaps %xmm8,128(%rcx); movaps %xmm9,144(%rcx); movaps %xmm10,160(%rcx)
    movaps %xmm11,176(%rcx); movaps %xmm12,192(%rcx); movaps %xmm13,208(%rcx); movaps %xmm14,224(%rcx); movaps %xmm15,240(%rcx)
    xorl %eax,%eax; ret
    .globl xw_longjmp
xw_longjmp:
    movl %edx,%eax; testl %eax,%eax; jnz 1f; incl %eax
1:  movq 0(%rcx),%rbx; movq 8(%rcx),%rbp; movq 16(%rcx),%rsi; movq 24(%rcx),%rdi
    movq 32(%rcx),%r12; movq 40(%rcx),%r13; movq 48(%rcx),%r14; movq 56(%rcx),%r15
    ldmxcsr 80(%rcx); fldcw 84(%rcx)
    movaps 96(%rcx),%xmm6; movaps 112(%rcx),%xmm7; movaps 128(%rcx),%xmm8; movaps 144(%rcx),%xmm9; movaps 160(%rcx),%xmm10
    movaps 176(%rcx),%xmm11; movaps 192(%rcx),%xmm12; movaps 208(%rcx),%xmm13; movaps 224(%rcx),%xmm14; movaps 240(%rcx),%xmm15
    movq 64(%rcx),%rsp; jmpq *72(%rcx)
