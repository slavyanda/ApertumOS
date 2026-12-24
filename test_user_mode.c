// QEMU-only EFI test. Built in a temporary directory by user_mode_test.py.
// Run exactly the Native allocator, mappings, IDT, and A1 path after handoff.
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
int _fltused;
void *memset(void *p, int v, L n) {
  B *b = p;
  while (n--) *b++ = v;
  return p;
}
void *memcpy(void *p, const void *q, L n) {
  B *b = p;
  const B *a = q;
  while (n--) *b++ = *a++;
  return p;
}
static inline void out(U port, B v) {
  asm volatile("outb %0,%w1" ::"a"(v), "Nd"(port));
}
// Stand in for a framebuffer outside guest RAM. Never dereferenced.
static U *video = (void *)0x60000000000ULL, pitch = 1, H = 1;
#include "pages.h"
#include "paging.h"
#include "timer.h"
#include "user_mode.h"

static void report(const char *s) {
  while (*s) out(0xe9, *s++);
}
static void number(U n) {
  if (n > 9) number(n / 10);
  out(0xe9, '0' + n % 10);
}
__attribute__((noreturn)) static void finish(U line) {
  if (line) {
    report("FAIL line "); number(line);
    report(" self-test "); number(userTestError);
    report(" trap "); number(userTestTrap);
    report(" error "); number(userFaultBits);
  }
  report("\n");
  out(0x501, line ? 0x11 : 0x10);
  for (;;) asm volatile("cli\n hlt");
}
#define CHECK(test) do { if (!(test)) finish(__LINE__); } while (0)

#include "test_gate_efi.h"

// These artificial faults exist only in the test EFI. Each probe writes to
// its exchange page first. A failed slice must not copy that write back.
static void testTermination(void) {
  U before = frameFree;
  B *code = newPages(1, 1, PAGE_LIMIT);
  CHECK(code);
  for (int timeout = 0; timeout < 2; timeout++) {
    // movb $42,(%rcx) followed by ud2 or an endless branch to itself.
    B probe[] = {0xc6,0x01,42, timeout ? 0xeb : 0x0f, timeout ? 0xfe : 0x0b};
    memcpy(code, probe, sizeof probe);
    userSlots[0] = userCreate(code, 1);
    CHECK(userSlots[0]);
    B reply = 7;
    L start = ticks;
    CHECK(userRun(0, &reply, 1) == (timeout ? 32 : 6));
    if (timeout) CHECK(ticks - start >= 10);
    CHECK(reply == 7 && !userSlots[0] && !userSavedStack);
  }
  CHECK(dropPages(code) && before == frameFree);
}

typedef struct { Package package; Ins code[4]; } CounterProgram;

#if USER_BENCH
// Same userRun path, four private roots, stack clearing and exchange size.
// Budget zero substitutes a bare ret for the interpreter, in this EFI only.
static void benchmark(CounterProgram *p, U budget) {
  B *stub = newPages(1, 1, PAGE_LIMIT);
  CHECK(stub);
  stub[0] = 0xc3;
  for (int i = 0; i < USER_SLOTS; ++i) {
    p->code[1].k = i + 1;
    if (budget) CHECK(userLoad(i, p, sizeof *p));
    else {
      userSlots[i] = userCreate(stub, 1);
      CHECK(userSlots[i]);
    }
  }
  A1Exchange q = {.budget = budget};
  L start = 0;
  U calls = 0;
  for (U round = 0; round <= 1024; ++round) {
    if (round == 1) start = ticks; // one untimed warmup per slot
    for (U i = 0; i < USER_SLOTS; ++i) {
      q.reg[1] = ~0u;
      CHECK(!userRun(i, &q, sizeof q));
      CHECK(q.budget == budget && q.used == budget && q.status == A1_MORE && !q.pc);
      CHECK(q.reg[1] == (budget ? (round+1)*(i+1)*(budget/4) : ~0u));
      if (round) ++calls;
    }
  }
  U elapsed = (U)(ticks - start);
  report(budget ? "BENCH A1 budget=" : "BENCH ret budget="); number(budget);
  report(" calls="); number(calls);
  report(" instructions="); number(calls * budget);
  report(" pit_ticks="); number(elapsed);
  report(" checks=ok\n");
  for (int i = 0; i < USER_SLOTS; ++i) userReset(i);
  CHECK(dropPages(stub));
}
#endif

// Access all 16 non-contiguous RAM pages, plus two distant stack pages.
// No debug hook is installed in published kernels.
asm(".text\n .globl touchStart,touchEnd\n"
    "touchStart:\n"
    "xorq %rax,%rax\n"
    "1: cmpb $0,(%rdx,%rax)\n jne 2f\n movb $42,(%rdx,%rax)\n"
    "addq $4096,%rax\n cmpq $65536,%rax\n jb 1b\n"
    "movb $19,-12000(%rsp)\n movb $23,-16000(%rsp)\n"
    "movb $1,(%rcx)\n retq\n"
    "2: ud2\n touchEnd:\n");
extern const B touchStart[],touchEnd[];
static void testDemand(void) {
  U baseline=frameFree,live=demandLive;
  B *text=newPages(1,1,PAGE_LIMIT);
  CHECK(text && (L)touchEnd-(L)touchStart<PAGE_BYTES);
  memcpy(text,touchStart,(L)touchEnd-(L)touchStart);
  for (int attempt=0;attempt<2;attempt++) {
    U before=frameFree;
    UserSpace *s=userCreate(text,1);
    CHECK(s && before-frameFree==14);
    for (U j=0;j<USER_RAM;j++) CHECK(!userBacking(s,UV_RAM+j));
    CHECK(!userResolve(s,userVA(UV_RAM),5) && !userResolve(s,userVA(UV_RAM),20));
    CHECK(!userResolve(s,userVA(UV_RAM+USER_RAM),6));
    CHECK(!userResolve(s,userVA(UV_STACK-1),6) && !userResolve(s,userVA(UV_STACK+USER_STACK),6));
    CHECK(!userResolve(s,userVA(UV_CODE),4) && !userResolve(s,0,4));
    B answer=0;
    CHECK(!userReadRam(s,&answer,1));
    if (!attempt) {
      // An exhausted pool produces the original fault. The slot is still
      // destructible and the failed request cannot consume extra frames.
      U free=frameFree,denied=demandDenied;
      frameFree=0;
      int trap=userSlice(s,&answer,1);
      frameFree=free;
      CHECK(trap==14 && !answer && demandDenied==denied+1 && demandLive==live);
    }
    U faults=demandFaults;
    CHECK(!userSlice(s,&answer,1) && answer==1);
    CHECK(demandFaults-faults==18 && demandLive-live==18);
    CHECK(before-frameFree==14+18 && userResident(s)==14+18);
    for (U i=0;i<USER_RAM;i++) {
      B *p=userBacking(s,UV_RAM+i);
      CHECK(p && *p==42 && !p[1] && !p[PAGE_BYTES-1]);
      CHECK((s->pt[UV_RAM+i] & (nxBit|7))==(nxBit|7));
      for (U j=0;j<i;j++) CHECK(p!=userBacking(s,UV_RAM+j));
    }
    userDestroy(s);
    CHECK(frameFree==before && demandLive==live);
  }
  CHECK(dropPages(text) && frameFree==baseline);
  report("Demand zero 14 base pages + 18 on access, exhaustion and cleanup OK\n");
}

static void kernel(void) {
  timer_init();
  userInit();
  A1Exchange q = {.budget = A1_MAX_STEPS};
  CounterProgram p = {
    .package = {.size = sizeof p, .count = 4},
    .code = {{20,1,0,0,0}, {8,1,0,0,1}, {19,1,0,0,0}, {9,0,0,0,0}}
  };
  if (!nxBit) {
    CHECK(!userSelfTest() && !userReady() && userTestError == 1);
    CHECK(!userLoad(0, &p, sizeof p) && userRun(0, &q, sizeof q) == USER_DENIED);
    report("PASS NX unavailable, A1 disabled");
    finish(0);
  }
  CHECK(userSelfTest() && userReady());
  checkGate(&userBsp);
  L cr4;
  asm volatile("movq %%cr4,%0":"=r"(cr4));
  CHECK((cr4&((1u<<16)|(1u<<8)|(1u<<22)|(1u<<2)))==4);
  report("PASS isolated transition page, IDT and per-CPU stack, no kernel identity map\n");
  U before = frameFree;
  CHECK(userRun(0, &q, sizeof q) == USER_DENIED);
  CHECK(!userLoad(-1, &p, sizeof p) && !userLoad(USER_SLOTS, &p, sizeof p));
  CHECK(!userLoad(0, &p, USER_PACKAGE*PAGE_BYTES + 1));
  for (int i = 0; i < USER_SLOTS; i++) {
    p.code[1].k = i + 1;
    CHECK(userLoad(i, &p, sizeof p));
  }
  CHECK(userRun(0, &q, PAGE_BYTES + 1) == USER_DENIED);
  // All slots read and write the same user virtual address. Each advances
  // its own counter by a different amount with no state in kernel registers.
  for (int j = 1; j <= 256; j++) {
    if (j == 128) CHECK(userSelfTest());
    for (int i = 0; i < USER_SLOTS; i++) {
      q.reg[1] = ~0u;
      CHECK(userRun(i, &q, sizeof q) == 0);
      CHECK(q.reg[1] == j*(i+1)*(q.budget/4) && q.used == q.budget);
      CHECK(q.status == A1_MORE && q.pc == 0);
    }
  }
  for (int slot=0;slot<USER_SLOTS;slot++) {
    L *root=userSlots[slot]->root;
    CHECK(testWalk(root,(L)&userBsp)==((L)&userBsp|nxBit|3));
    CHECK(!testWalk(root,(L)kernelRoot) && !testWalk(root,(L)userSlots[slot]));
    for (int peer=0;peer<USER_SLOTS;peer++)
      CHECK(!testWalk(root,(L)userBacking(userSlots[peer],UV_RAM)));
  }
  userReset(0);
  testTermination();
  testDemand();
  CHECK(userRun(1, &q, sizeof q) == 0 && q.reg[1] == 257*2*(q.budget/4));
  for (int i = 0; i < USER_SLOTS; i++) {
    userReset(i);
    userReset(i);
  }
  CHECK(memoryCheck() && frameFree == before);
#if USER_BENCH
  benchmark(&p, 0);
  benchmark(&p, 4);
  benchmark(&p, 1024);
  CHECK(memoryCheck() && frameFree == before);
#endif
  report("PASS CPL3, private CR3, A1, faults, PIT timeout, cleanup");
  finish(0);
}

typedef L (*Fn)(void *, ...);
static B map[512*1024] __attribute__((aligned(8)));
L boot(void *image, void *table) {
  Fn *bs = *(Fn **)((B *)table + 96);
  for (int i = 0; i < 4; i++) {
    L len = sizeof map, key, step;
    U ver;
    CHECK(!bs[7](&len, map, &key, &step, &ver));
    if (!bs[29](image, key)) {
      asm volatile("cli");
      CHECK(memoryInit(map, len, step));
      enterKernel((L)kernelRoot, stackBase + (STACK_PAGES+1)*PAGE_BYTES,
                  &gdtr, kernel);
    }
  }
  finish(__LINE__);
}
