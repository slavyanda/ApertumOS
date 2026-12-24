// Each CPU owns its privilege transition state. Only embedded text pages
// are executable. A1 packages, arguments, heap and stack are NX.
#include "a1_engine.h"

asm(".section .rdata,\"dr\"\n"
    ".globl userProgram, userProgramEnd\n"
    "userProgram:\n .incbin \"a1_user.bin\"\n userProgramEnd:\n .text");
extern const B userProgram[], userProgramEnd[];

enum {
  USER_SLOTS = 4, USER_RAM = 16, USER_PACKAGE = 8, USER_STACK = 4,
  // Virtual page indices in the first 2 MiB of PML4[256]. Leave gaps around
  // every mapping. The entire identity map is supervisor-only.
  UV_GATE = 1, UV_CODE = 3, UV_DATA = 32, UV_RAM = UV_DATA + 2,
  UV_PACKAGE = UV_RAM + USER_RAM + 1, UV_STACK = UV_PACKAGE + USER_PACKAGE + 1,
  USER_PTE = 5, USER_DENIED = 257
};
static L userVA(U page) { return 0xffff800000000000ULL + page * PAGE_BYTES; }
typedef struct {
  L root[512], pdpt[512], pd[512], pt[512];
  B data[PAGE_BYTES];
  B package[USER_PACKAGE * PAGE_BYTES], stack[PAGE_BYTES]; // Only the top page is committed on launch.
} UserSpace;
_Static_assert(sizeof(UserSpace) % PAGE_BYTES == 0, "page-aligned user allocation");

static UserSpace *userSlots[USER_SLOTS];
static B *userImage;
static U userImagePages, userTestError, userTestTrap;
static int userPassed;
static int userReady(void) { return userPassed; }

// RSP0 must never point into the suspended kernel call. All handlers used
// during a slice are assembly leaves: even a broken user stack can fault.
typedef struct __attribute__((packed)) {
  U reserved;
  L rsp[3], spare, ist[7], last;
  unsigned short unused, ioMap;
} UserTSS;
_Static_assert(sizeof(UserTSS)==104,"x86-64 TSS");

#include "native_context.h"

// RSP0 points to the 16-byte-aligned anchor immediately above the interrupt
// stack. On a CPL3 trap the CPU pushes 40 bytes. A normalized error and
// reason put the anchor at [rsp+56]. No user register, FS or GS selects
// kernel state. Per-core GDTs avoid sharing a busy TSS descriptor.
typedef struct __attribute__((aligned(64))) UserCpu {
  NativeRegs *volatile active;
  volatile L savedStack,faultAddress;
  volatile U faultBits,budget;
  U timerUnit;
  UserTSS tss;
  L segments[7];
  B irqStack[2*PAGE_BYTES] __attribute__((aligned(16)));
  struct UserCpu *anchor __attribute__((aligned(16)));
} UserCpu;
_Static_assert(__builtin_offsetof(UserCpu,active)==0 &&
               __builtin_offsetof(UserCpu,savedStack)==8 &&
               __builtin_offsetof(UserCpu,faultAddress)==16 &&
               __builtin_offsetof(UserCpu,faultBits)==24 &&
               __builtin_offsetof(UserCpu,budget)==28 &&
               __builtin_offsetof(UserCpu,anchor)%16==0,"CPL3 transition offsets");
static UserCpu userBsp;
#define nativeActive (userBsp.active)
#define userSavedStack (userBsp.savedStack)
#define userFaultAddress (userBsp.faultAddress)
#define userFaultBits (userBsp.faultBits)
#define userBudget (userBsp.budget)

// RCX = root, RDX = private CPU record. Integer registers are kernel-owned.
// TS blocks use of the kernel's x87/SIMD state. The interpreter is compiled
// with general registers only. Preserve Win64 nonvolatiles across every exit.
__attribute__((naked,noinline))
static int userEnter(L root,UserCpu *cpu) {
  asm volatile(
    "pushfq\n cli\n cld\n pushq %rbp\n pushq %rbx\n pushq %rdi\n pushq %rsi\n"
    "pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
    "movq %cr0,%rax\n pushq %rax\n movq %rsp,8(%rdx)\n"
    "orq $8,%rax\n movq %rax,%cr0\n movq %rcx,%cr3\n"
    "jmp nativeRestore");
}

// Normalized frame: result, error, RIP, CS, RFLAGS, RSP, SS. Never return
// to an untrusted RIP after an exception or interpret a kernel fault as A1.
__attribute__((naked,used))
static void userLeave(void) {
  asm volatile(
    "cld\n cmpw $0x1b,24(%rsp)\n jne fault\n"
    "movq 56(%rsp),%rcx\n cmpq $0,8(%rcx)\n je fault\n"
    "movl 8(%rsp),%eax\n movl %eax,24(%rcx)\n"
    "movl (%rsp),%edx\n movq kernelRoot(%rip),%rax\n movq %rax,%cr3\n"
    "movw $16,%ax\n movw %ax,%ds\n movw %ax,%es\n movw %ax,%ss\n"
    "movq 8(%rcx),%rsp\n movq $0,8(%rcx)\n"
    "popq %rax\n movq %rax,%cr0\n movl %edx,%eax\n"
    "popq %r15\n popq %r14\n popq %r13\n popq %r12\n"
    "popq %rsi\n popq %rdi\n popq %rbx\n popq %rbp\n popfq\n retq");
}
#define USER_TRAP(name, padding, result) \
  __attribute__((naked)) static void name(void) { \
    asm volatile(padding "pushq $" #result "\n jmp userLeave"); \
  }
USER_TRAP(userReturn, "pushq $0\n", 0)
USER_TRAP(userDivide, "pushq $0\n", 256) // vector 0 is distinct from success
USER_TRAP(userDebug, "pushq $0\n", 1)
USER_TRAP(userInvalid, "pushq $0\n", 6)
USER_TRAP(userNoFPU, "pushq $0\n", 7)
USER_TRAP(userNoSegment, "", 11)
USER_TRAP(userStackFault, "", 12)
USER_TRAP(userProtection, "", 13)
__attribute__((naked)) static void userPageFault(void) {
  asm volatile("cmpw $0x1b,16(%rsp)\n jne fault\n"
               "pushq %rax\n pushq %rcx\n movq 64(%rsp),%rcx\n"
               "movq %cr2,%rax\n movq %rax,16(%rcx)\n"
               "popq %rcx\n popq %rax\n pushq $14\n jmp nativeSuspend");
}
USER_TRAP(userAlignment, "", 17)
#undef USER_TRAP

// The instruction quota also works without a routed IRQ0. When PIT ticks
// are available, bound a single call independently of the interpreter.
__attribute__((naked))
static void userTimer(void) {
  asm volatile("cmpw $0x1b,8(%rsp)\n jne tick_irq\n"
               "pushq %rax\n movq 48(%rsp),%rax\n decl 28(%rax)\n popq %rax\n jne tick_irq\n"
               "incq ticks(%rip)\n pushq %rax\n movb $32,%al\n outb %al,$32\n popq %rax\n"
               "pushq $0\n pushq $32\n jmp nativeSuspend");
}

// Take ownership of all paths from CPL3 to CPL0. No firmware-provided
// SYSCALL/SYSENTER target may bypass the DPL3 interrupt gate.
static void userDisableFastCalls(void) {
  U a, b, c, d;
  asm volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(0xc0000080u));
  asm volatile("wrmsr" :: "a"(a & ~1u), "d"(d), "c"(0xc0000080u));
  asm volatile("cpuid" : "=a"(a),"=b"(b),"=c"(c),"=d"(d) : "a"(1));
  if (d & (1u << 11))
    asm volatile("wrmsr" :: "a"(0), "d"(0), "c"(0x174));
}

// Called with IF clear, once on each CPU that can enter user mode.
static void userCpuInit(UserCpu *cpu) {
  userDisableFastCalls();
  cpu->anchor=cpu;
  cpu->tss.rsp[0]=(L)&cpu->anchor;
  cpu->tss.ioMap=sizeof cpu->tss;
  L base=(L)&cpu->tss;
  memcpy(cpu->segments,gdt,sizeof gdt);
  cpu->segments[5]=(sizeof cpu->tss-1) | ((base & 0xffffff) << 16) |
                   (0x89ULL << 40) | ((base & 0xff000000) << 32);
  cpu->segments[6]=base >> 32;
  struct __attribute__((packed)) { unsigned short limit; L base; }
    table={sizeof cpu->segments-1,(L)cpu->segments};
  asm volatile("lgdt %0\n ltr %w1"::"m"(table),"r"(0x28):"memory");
}

static void userInit(void) {
  L bytes = (L)userProgramEnd - (L)userProgram;
  if (!nxBit || !bytes || bytes > (UV_DATA-UV_CODE-1)*PAGE_BYTES || userImage)
    return;
  userImagePages = (bytes + PAGE_BYTES - 1) / PAGE_BYTES;
  userImage = newPages(1 + userImagePages, 1, PAGE_LIMIT);
  if (!userImage) return;
  userImage[0] = 0xcd; userImage[1] = 0x80; // ret lands on int 0x80
  memcpy(userImage + PAGE_BYTES, userProgram, bytes);

  L flags;
  asm volatile("pushfq\n popq %0\n cli" : "=r"(flags) :: "memory");
  userCpuInit(&userBsp);
  setGate(0, userDivide, 0x8e00);
  setGate(1, userDebug, 0x8e00);
  setGate(6, userInvalid, 0x8e00);
  setGate(7, userNoFPU, 0x8e00);
  setGate(11, userNoSegment, 0x8e00);
  setGate(12, userStackFault, 0x8e00);
  setGate(13, userProtection, 0x8e00);
  setGate(14, userPageFault, 0x8e00);
  setGate(17, userAlignment, 0x8e00);
  setGate(32, userTimer, 0x8e00);
  setGate(128, userReturn, 0xee00);
  setGate(129, nativeGate, 0xee00);
  asm volatile("pushq %0\n popfq" :: "r"(flags) : "memory", "cc");
}

static void userMap(UserSpace *s, U index, B *base, U count, L flags) {
  for (U i = 0; i < count; ++i)
    s->pt[index+i] = (L)(base + i*PAGE_BYTES) | USER_PTE | flags;
}
// Allocate only on non-present CPL3 data accesses. Instruction fetch,
// read-only, guard and supervisor faults must still terminate the caller.
// The exception gate has already switched back to the kernel CR3 and stack.
static U demandLive,demandFaults,demandDenied;
static B *userBacking(UserSpace *s,U page) {
  return (B *)(s->pt[page]&0x000ffffffffff000ULL);
}
static int userResolve(UserSpace *s,L address,U bits) {
  if (bits!=4 && bits!=6) return 0;
  L relative=address-userVA(0);
  if (relative>=512*PAGE_BYTES) return 0;
  U page=relative/PAGE_BYTES;
  if ((page-UV_RAM>=USER_RAM && page-UV_STACK>=USER_STACK-1) || s->pt[page]) return 0;
  B *backing=newPages(1,1,PAGE_LIMIT);
  if (!backing) { ++demandDenied; return 0; }
  userMap(s,page,backing,1,nxBit|PTE_WRITE);
  ++demandFaults;
  ++demandLive;
  return 1;
}
static void userReleaseLazy(UserSpace *s,U page) {
  B *p=userBacking(s,page);
  if (!p) return;
  s->pt[page]=0;
  memset(p,0,PAGE_BYTES);
  dropPages(p);
  --demandLive;
}
static inline int userReadRam(UserSpace *s,void *out,U n) {
  if (n>USER_RAM*PAGE_BYTES) return 0;
  for (U j=0;n;++j) {
    U count=n>PAGE_BYTES?PAGE_BYTES:n;
    B *p=userBacking(s,UV_RAM+j);
    if (!p) return 0;
    memcpy((B *)out+j*PAGE_BYTES,p,count);
    n-=count;
  }
  return 1;
}
static int userResume(UserSpace *s,NativeRegs *regs,U budget) {
  if (nativeActive || userSavedStack || !budget) return USER_DENIED;
  // Include any new supervisor tables (e.g. BARs added since launch).
  memcpy(s->root,kernelRoot,256*sizeof(L));
  userBudget=budget;
  nativeActive=regs;
  int trap;
  do {
    trap=userEnter((L)s->root,&userBsp);
    // CR3 reload on re-entry invalidates translations for the new page.
    // Keep the remaining PIT budget, even across many lazy allocations.
  } while (trap==14 && regs->sp>=userVA(UV_STACK) && regs->sp<userVA(UV_STACK+USER_STACK) &&
           userResolve(s,userFaultAddress,userFaultBits));
  nativeActive=0;
  return trap;
}

static UserSpace *userCreate(B *text, U pages) {
  UserSpace *s = newPages(sizeof(UserSpace)/PAGE_BYTES, 1, PAGE_LIMIT);
  if (!s) return 0;
  s->root[256] = (L)s->pdpt | USER_PTE | PTE_WRITE;
  s->pdpt[0] = (L)s->pd | USER_PTE | PTE_WRITE;
  s->pd[0] = (L)s->pt | USER_PTE | PTE_WRITE;
  userMap(s, UV_GATE, userImage, 1, 0);
  userMap(s, UV_CODE, text, pages, 0);
  userMap(s, UV_DATA, s->data, 1, nxBit | PTE_WRITE);
  userMap(s, UV_PACKAGE, s->package, USER_PACKAGE, nxBit);
  userMap(s, UV_STACK+USER_STACK-1, s->stack, 1, nxBit | PTE_WRITE);
  return s;
}
static inline U userResident(const UserSpace *s) {
  if (!s) return 0;
  U pages=sizeof *s/PAGE_BYTES;
  for (U i=0;i<USER_RAM;i++) pages+=!!s->pt[UV_RAM+i];
  for (U i=0;i<USER_STACK-1;i++) pages+=!!s->pt[UV_STACK+i];
  return pages;
}
static void userDestroy(UserSpace *s) {
  if (!s) return;
  for (U j=0;j<USER_RAM;j++) userReleaseLazy(s,UV_RAM+j);
  for (U j=0;j<USER_STACK-1;j++) userReleaseLazy(s,UV_STACK+j);
  memset(s, 0, sizeof *s);
  dropPages(s);
}

static NativeRegs userPrepare(UserSpace *s,const void *data,U n) {
  // The A1 interpreter starts with an empty stack on every quantum.
  for (U j=0;j<USER_STACK-1;j++) {
    B *p=userBacking(s,UV_STACK+j);
    if (p) memset(p,0,PAGE_BYTES);
  }
  memset(s->data, 0, sizeof s->data);
  memcpy(s->data, data, n);
  memset(s->stack, 0, sizeof s->stack);
  // 32 bytes Win64 shadow space and a return address, RSP mod 16 = 8.
  L gate = userVA(UV_GATE);
  memcpy(s->stack + sizeof s->stack - 40, &gate, 8);
  return (NativeRegs){.ip=userVA(UV_CODE),.sp=userVA(UV_STACK+USER_STACK)-40,
                      .cx=userVA(UV_DATA),.dx=userVA(UV_RAM),.r8=userVA(UV_PACKAGE)};
}
static int userSlice(UserSpace *s, void *data, U n) {
  NativeRegs regs=userPrepare(s,data,n);
  int trap=userResume(s,&regs,10);
  if (!trap) memcpy(data, s->data, n);
  return trap;
}

static void userReset(int slot) {
  if ((U)slot >= USER_SLOTS) return;
  userDestroy(userSlots[slot]);
  userSlots[slot] = 0;
}
static int userLoad(int slot, const void *package, U n) {
  if (!userReady() || (U)slot >= USER_SLOTS || !package || !n ||
      n > USER_PACKAGE*PAGE_BYTES) return 0;
  userReset(slot);
  UserSpace *s = userCreate(userImage + PAGE_BYTES, userImagePages);
  if (!s) return 0;
  memcpy(s->package, package, n);
  userSlots[slot] = s;
  return 1;
}
static int userRun(int slot, void *data, U n) {
  if (!userReady() || (U)slot >= USER_SLOTS || !userSlots[slot] ||
      !data || !n || n > PAGE_BYTES || userSavedStack) return USER_DENIED;
  int trap = userSlice(userSlots[slot], data, n);
  if (trap) userReset(slot);
  return trap;
}

// These tiny built-in probes execute at CPL3 in temporary spaces. No probe
// text or diagnostic addresses are mapped into a running application's VA.
asm(".text\n .globl userProbe, userProbeEnd\n"
    "userProbe:\n"
    "cmpb $1,(%rcx)\n je 1f\n cmpb $2,(%rcx)\n je 2f\n"
    "cmpb $3,(%rcx)\n je 3f\n cmpb $4,(%rcx)\n je 4f\n"
    "cmpb $5,(%rcx)\n je 5f\n cmpb $6,(%rcx)\n je 6f\n"
    "cmpb $7,(%rcx)\n je 7f\n cmpb $8,(%rcx)\n je 8f\n"
    "cmpb $9,(%rcx)\n je 9f\n"
    "movw %cs,%ax\n movb %al,(%rcx)\n movb (%rdx),%al\n movb %al,1(%rcx)\n"
    "movb (%r8),%al\n movb %al,(%rdx)\n retq\n"
    "1: movq 8(%rcx),%rax\n movb (%rax),%al\n retq\n"  // supervisor read
    "2: movb $0,(%r8)\n retq\n"                         // RO package
    "3: movb $0xc3,(%rip)\n retq\n"                     // RX text
    "4: movb $0,-16384(%rsp)\n retq\n"                  // stack guard
    "5: movb $0xc3,(%rdx)\n jmpq *%rdx\n"               // NX data
    "6: inb $0x80,%al\n retq\n"                         // I/O permission
    "7: ud2\n retq\n"
    "8: pxor %xmm0,%xmm0\n retq\n"                      // CR0.TS
    "9: xorl %eax,%eax\n divl %eax\n retq\n"
    "userProbeEnd:\n");
extern const B userProbe[], userProbeEnd[];

// Also execute the actual linked interpreter. This catches accidental SIMD,
// absolute references, a stale entry ABI or an invalid return trampoline.
static int userInterpreterTest(UserSpace *s) {
  const Ins code[] = {{1,1,0,0,71}, {19,1,0,0,0}, {20,2,0,0,0}, {0}};
  Package *p = (Package *)s->package;
  p->count = sizeof code / sizeof code[0];
  p->size = sizeof *p + sizeof code;
  memcpy(p+1, code, sizeof code);
  A1Exchange q = {.budget = p->count};
  userTestTrap = userSlice(s, &q, sizeof q);
  return !userTestTrap && q.status == A1_EXIT && q.used == p->count &&
         q.reg[2] == 71 && userBacking(s,UV_RAM) && userBacking(s,UV_RAM)[0]==71;
}

static int userSelfTest(void) {
  static const struct { U command, trap, bits; } tests[] = {
    {1,14,5}, {2,14,7}, {3,14,7}, {4,14,6}, {5,14,21},
    {6,13,0}, {7,6,0}, {8,7,0}, {9,256,0}
  };
  U freeBefore = frameFree;
  L bytes = (L)userProbeEnd - (L)userProbe;
  userTestError = 1;
  userTestTrap = userPassed = 0;
  if (!userImage || !bytes || bytes > PAGE_BYTES || userSavedStack) return 0;
  userTestError = 2;
  B *text = newPages(1, 1, PAGE_LIMIT);
  if (!text) return 0;
  memcpy(text, userProbe, bytes);
  UserSpace *a = userCreate(text, 1), *b = userCreate(text, 1);
  if (!a || !b) goto done;
  a->package[0] = 71;
  b->package[0] = 83;
  for (U i = 0; i < 4; ++i) {
    UserSpace *s = (i & 1) ? b : a;
    B d[2] = {0, 255};
    userTestError = i + 3;
    userTestTrap = userSlice(s, d, sizeof d);
    if (userTestTrap || d[0] != 0x1b || d[1] != (i < 2 ? 0 : s->package[0]))
      goto done;
  }
  for (U i = 0; i < sizeof tests/sizeof tests[0]; ++i) {
    L d[2] = {tests[i].command, (L)userBacking(b,UV_RAM)};
    userTestError = i + 7;
    userTestTrap = userSlice(a, d, sizeof d);
    if (userTestTrap != tests[i].trap || userFaultBits != tests[i].bits) goto done;
  }
  userTestError = 16;
  userDestroy(a);
  a = userCreate(text, 1);
  if (!a) goto done;
  B d[2] = {0, 255};
  userTestTrap = userSlice(a, d, sizeof d);
  if (userTestTrap || d[0] != 0x1b || d[1] || !userBacking(b,UV_RAM) || userBacking(b,UV_RAM)[0]!=83) goto done;
  userTestError = 18;
  userDestroy(a);
  a = userCreate(userImage + PAGE_BYTES, userImagePages);
  if (!a || !userInterpreterTest(a)) goto done;
  userTestError = 0;
done:
  userDestroy(a);
  userDestroy(b);
  dropPages(text);
  if (freeBefore != frameFree) userTestError = 17;
  userPassed = !userTestError;
  return userPassed;
}
