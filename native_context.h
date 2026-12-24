// Saved outside the user page tables. SYSV integer ABI, one active
// transition per CPU. No user pointer is used as a kernel destination.
// FXSAVE64 images are always private kernel data. A1 has no FP state.
// An APN1 task may move between window slots, so the kernel rebinds the
// pointer immediately before each dispatch, including remote dispatch.
typedef struct __attribute__((aligned(16))) {
  unsigned short control,status;
  B tag,pad;
  unsigned short opcode;
  L ip,dp;
  U mxcsr,mask;
  B registers[480];
} NativeFx;
_Static_assert(sizeof(NativeFx)==512 && __builtin_offsetof(NativeFx,mxcsr)==24,"FXSAVE64");
typedef struct {
  L ax, bx, cx, dx, si, di, bp, r8, r9, r10, r11, r12, r13, r14, r15;
  L ip, sp, flags;
  NativeFx *fx;
} NativeRegs;
_Static_assert(sizeof(NativeRegs)==152 && __builtin_offsetof(NativeRegs,fx)==144, "CPL3 register ABI");
enum { NATIVE_CALL=129, NATIVE_QUANTUM=32, NATIVE_CONST=20 };


// userEnter saved the kernel stack with interrupts masked. Build the IRET
// frame on the private transition stack. Read the outgoing GPRs before
// switching away from kernel CR3. There is no user mapping of NativeRegs.
// Allow only arithmetic flags and DF across preemption. The kernel forces
// IF, CS, SS and data selectors and never restores IOPL, NT or TF.
USER_GATE
static void nativeRestore(void) {
  asm volatile(
    "movq 40(%rdx),%rsp\n movq %rcx,16(%rsp)\n movq %rcx,%r8\n"
    "movq (%rdx),%rax\n"
    "pushq $0x23\n pushq 128(%rax)\n movq 136(%rax),%rcx\n"
    "andl $0xcd5,%ecx\n orl $0x202,%ecx\n pushq %rcx\n"
    "pushq $0x1b\n pushq 120(%rax)\n"
    "pushq (%rax)\n pushq %r8\n"
    "movw $0x23,%cx\n movw %cx,%ds\n movw %cx,%es\n movw %cx,%fs\n movw %cx,%gs\n"
    "movq 8(%rax),%rbx\n movq 16(%rax),%rcx\n movq 24(%rax),%rdx\n"
    "movq 32(%rax),%rsi\n movq 40(%rax),%rdi\n movq 48(%rax),%rbp\n"
    "movq 56(%rax),%r8\n movq 64(%rax),%r9\n movq 72(%rax),%r10\n"
    "movq 80(%rax),%r11\n movq 88(%rax),%r12\n movq 96(%rax),%r13\n"
    "movq 104(%rax),%r14\n movq 112(%rax),%r15\n popq %rax\n movq %rax,%cr3\n popq %rax\n iretq");
}

// Normalized trap prefix is identical to userLeave. A timer may interrupt
// any instruction. Preserve all GPRs, including the compiler's scratch set.
USER_GATE
static void nativeSuspend(void) {
  asm volatile(
    "cld\n cmpw $0x1b,24(%rsp)\n jne fault\n"
    // After saving RAX the CPU-private link lies 64 bytes above RSP.
    "pushq %rax\n movq 72(%rsp),%rax\n movq %rax,%cr3\n"
    "movq 64(%rsp),%rax\n movq (%rax),%rax\n testq %rax,%rax\n jz fault\n"
    "movq %rbx,8(%rax)\n movq %rcx,16(%rax)\n movq %rdx,24(%rax)\n"
    "movq %rsi,32(%rax)\n movq %rdi,40(%rax)\n movq %rbp,48(%rax)\n"
    "movq %r8,56(%rax)\n movq %r9,64(%rax)\n movq %r10,72(%rax)\n"
    "movq %r11,80(%rax)\n movq %r12,88(%rax)\n movq %r13,96(%rax)\n"
    "movq %r14,104(%rax)\n movq %r15,112(%rax)\n"
    "popq %rdx\n movq %rdx,0(%rax)\n"
    "movq 16(%rsp),%rdx\n movq %rdx,120(%rax)\n"
    "movq 40(%rsp),%rdx\n movq %rdx,128(%rax)\n"
    "movq 32(%rsp),%rdx\n movq %rdx,136(%rax)\n jmp userUnwind");
}
USER_GATE static void nativeGate(void) {
  asm volatile("pushq $0\n pushq $129\n jmp nativeSuspend");
}
