// Test image only. Keep an automatic variable and a register live over
// system calls and timer-driven context switches.
typedef unsigned int U;
__attribute__((section(".entry")))
void start(volatile U *q, U *ram, const U *arg) {
  volatile U local=arg[0];
  const char *alphabet="abcdefgh";
  ram[0]=0;
  q[0]=alphabet[local&7];
  asm volatile("int $0x81" ::: "memory","cc");
  while (q[1]) asm volatile("pause");
  ram[0]=local+q[2];
  q[0]=ram[0];
  asm volatile("int $0x81" ::: "memory","cc");
  if (q[3]==1) asm volatile("ud2");
  if (q[3]==2) *(volatile char *)alphabet=0;
  if (q[3]==3) *(volatile U *)arg=0;
  if (q[3]==4) asm volatile("movq $1,%%rsp; int $0x81" ::: "memory");
}
