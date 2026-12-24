// PIT channel 0, IRQ0. Keep a polling fallback for machines without legacy IRQ
// routing.
typedef struct __attribute__((packed)) {
  unsigned short low, cs, flags, mid;
  U high, res;
} Gate;
#define USER_GATE __attribute__((naked,used,section(".gate")))
static Gate gates[256] __attribute__((aligned(4096)));
_Static_assert(sizeof gates==4096,"one IDT page");
static volatile L ticks __attribute__((used));
__attribute__((naked)) void tick_irq(void) {
  asm volatile("pushq %rax\n incq ticks(%rip)\n movb $32,%al\n outb %al,$32\n "
               "popq %rax\n iretq");
}
USER_GATE void spurious(void) { asm volatile("iretq"); }
USER_GATE void fault(void) { asm volatile("cli\n1: hlt\njmp 1b"); }
// Call with interrupts disabled. Only the explicit user return gate is DPL3.
static void setGate(U vector, void (*handler)(void), U flags) {
  L a = (L)handler;
  unsigned short cs;
  asm volatile("mov %%cs,%0" : "=r"(cs));
  gates[vector] = (Gate){a, cs, flags, a >> 16, a >> 32, 0};
}
static void timer_init() {
  for (int i = 0; i < 256; i++)
    setGate(i, i == 32 ? tick_irq : i == 39 ? spurious : fault, 0x8e00);
  struct __attribute__((packed)) {
    unsigned short limit;
    L base;
  } idt = {sizeof gates - 1, (L)gates};
  asm volatile("lidt %0" ::"m"(idt) : "memory");
  out(32, 17);
  out(160, 17);
  out(33, 32);
  out(161, 40);
  out(33, 4);
  out(161, 2);
  out(33, 1);
  out(161, 1);
  out(33, 254);
  out(161, 255);
  out(67, 54);
  out(64, 11932 & 255);
  out(64, 11932 >> 8);
  asm volatile("sti");
}
