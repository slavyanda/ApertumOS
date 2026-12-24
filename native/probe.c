// QEMU fixture. Keep integer, x87, MXCSR and SSE2 state live over the
// syscall, an arbitrary number of timer slices and migration between CPUs.
typedef unsigned int U;
__attribute__((section(".entry")))
void start(volatile U *q, U *ram, const U *arg) {
  if (q[11]) {
    const U index=arg[0],value=0x2a000000u+index;
    volatile U *p=(volatile U *)(0xffff800000000000ULL+4096ULL*q[11]);
    U words=1024*q[12];
    if (p[0] || p[words-1]) __builtin_trap();
    p[0]=value;
    p[words-1]=value+13;
    q[13]=p[0]+p[words-1];
    asm volatile("int $0x81" ::: "memory","cc");
    if (index==0) p[0]=1;                      // sealed
    if (index==1) p[-1]=1;                     // lower guard
    if (index==2) p[words]=1;                  // upper guard
    if (index==3) q[14]=p[0];                  // released
    if (index==4) q[14]=p[0]+p[words-1];       // decommitted
    if (index==5) ((void (*)(void))p)();       // NX
    if (index==6) p[1024]=1;                   // absent and sealed
    if (index>=7) q[14]=p[0]+p[words-1]+p[1024];
    asm volatile("int $0x81" ::: "memory","cc");
    return;
  }
  volatile U local=arg[0];
  const char *alphabet="abcdefgh";
  ram[0]=0;
  q[0]=alphabet[local&7];
  U token=0x5a000000u|local, round=0x1f80|((local&3)<<13);
  asm volatile(
      "movd %%xmm15,28(%0)\n stmxcsr 32(%0)\n fnstcw 36(%0)\n"
      "movd %1,%%xmm15\n fildl %2\n ldmxcsr %3\n"
      "int $0x81\n 1: cmpl $0,4(%0)\n je 2f\n pause\n jmp 1b\n"
      "2: movd %%xmm15,16(%0)\n stmxcsr 20(%0)\n fistpl 24(%0)"
      ::"r"(q),"r"(token),"m"(token),"m"(round):"xmm15","st","memory","cc");
  volatile double value=local+.5;
  q[10]=(U)(value*2.0);
  ram[0]=local+q[2];
  q[0]=ram[0];
  asm volatile("int $0x81" ::: "memory","cc");
  if (q[3]==1) asm volatile("ud2");
  if (q[3]==2) *(volatile char *)alphabet=0;
  if (q[3]==3) *(volatile U *)arg=0;
  if (q[3]==4) asm volatile("movq $1,%%rsp; int $0x81" ::: "memory");
  if (q[3]==5) {
    U unmask=0x1f00;
    asm volatile("ldmxcsr %0\n pxor %%xmm0,%%xmm0\n divsd %%xmm0,%%xmm0" ::
                 "m"(unmask):"xmm0");
  }
  if (q[3]==6) {
    unsigned short ctl=0x37e;
    asm volatile("fldcw %0\n fldz\n fldz\n fdivp\n fwait"::"m"(ctl):"st");
  }
}
