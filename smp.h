// Fixed worker threads on application processors. Only the BSP publishes
// jobs. Workers sleep with HLT between requests. The BSP retains ownership
// of page allocation, scheduling decisions, the PIC and the desktop state.
#include "smp_start.h"
enum { AP_IPI=241, AP_STACK=16 };
enum { AP_OFFLINE, AP_READY, AP_QUEUED, AP_RUNNING, AP_DONE, AP_REJECTED };
typedef void (*ApFunction)(void *);
typedef struct __attribute__((aligned(64))) {
  U state, id, runs, identity;
  ApFunction function;
  void *context;
  L stack;
} ApThread;
static ApThread apThreads[SMP_LIMIT];
static U smpOnline=1, smpFailed;
// The BSP is the only waiter. A completion interrupt is needed only if
// the BSP is about to sleep on this particular worker's result.
static U apWaiting,apSleeps,apSignals;
static int apCanWake;
static volatile U *apMmio __attribute__((used));
static int apExtended;
static L apMsr(U id) {
  U a,d;
  asm volatile("rdmsr":"=a"(a),"=d"(d):"c"(id));
  return a|((L)d<<32);
}
static void apWriteMsr(U id,L value) {
  asm volatile("wrmsr"::"a"((U)value),"d"((U)(value>>32)),"c"(id):"memory");
}
static U apRead(U reg) {
  return apExtended?(U)apMsr(0x800+reg):apMmio[4*reg];
}
static void apWrite(U reg,U v) {
  if (apExtended) apWriteMsr(0x800+reg,v);
  else apMmio[4*reg]=v;
}
static U apIdentity(void) {
  U id=apRead(2);
  return apExtended?id:id>>24;
}
#define AP_ACK \
  "pushq %rax\n movq apMmio(%rip),%rax\n testq %rax,%rax\n" \
  "jz 1f\n movl $0,0xb0(%rax)\n jmp 2f\n" \
  "1: pushq %rcx\n pushq %rdx\n xorl %eax,%eax\n xorl %edx,%edx\n" \
  "movl $0x80b,%ecx\n wrmsr\n popq %rdx\n popq %rcx\n" \
  "2: popq %rax\n"
__attribute__((naked,used)) static void apInterrupt(void) {
  asm volatile(AP_ACK "iretq");
}
static int apIdle(void) {
  if (apExtended) return 1;
  for (U j=0;j<800000;j++) {
    if (!(apRead(0x30)&0x1000)) return 1;
    asm volatile("pause");
  }
  return 0;
}
static int apSend(U id,U command) {
  if (apExtended) {
    apWriteMsr(0x830,((L)id<<32)|command);
    return 1;
  }
  if (id>254 || !apIdle()) return 0;
  apWrite(0x31,id<<24);
  apWrite(0x30,command);
  return apIdle();
}
static U apState(ApThread *t) {
  return __atomic_load_n(&t->state,__ATOMIC_ACQUIRE);
}
static void apSet(ApThread *t,U state) {
  __atomic_store_n(&t->state,state,__ATOMIC_RELEASE);
}
static int apChange(ApThread *t,U from,U to) {
  return __atomic_compare_exchange_n(&t->state,&from,to,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
__attribute__((noreturn)) static void apRun(ApThread *t) {
  // Leave the temporary SIPI GDT and invalidate this CPU's execution alias
  // before the boot CPU is allowed to prepare the next handoff.
  asm volatile("lgdt %0\n invlpg (%1)"::"m"(gdtr),"r"(apLow):"memory");
  struct __attribute__((packed)) { unsigned short limit; L base; }
    idt={sizeof gates-1,(L)gates};
  asm volatile("lidt %0"::"m"(idt):"memory");
  L msr=apMsr(0x1b);
  if (!(msr&0x800)) apWriteMsr(0x1b,msr|0x800);
  if (apExtended && !(msr&0x400)) apWriteMsr(0x1b,msr|0xc00);
  t->identity=apIdentity();
  L sp,cr3;
  asm volatile("movq %%rsp,%0\n movq %%cr3,%1":"=r"(sp),"=r"(cr3));
  if (t->identity!=t->id || cr3!=(L)kernelRoot ||
      sp<t->stack+PAGE_BYTES || sp>=t->stack+(AP_STACK+1)*PAGE_BYTES) {
    apSet(t,AP_REJECTED);
    for (;;) asm volatile("cli\n hlt");
  }
  // Only the explicit work IPI is used. Do not route a second PIT here.
  U maximum=(apRead(3)>>16)&255;
  apWrite(0x32,1u<<16);
  apWrite(0x35,1u<<16);
  apWrite(0x36,1u<<16);
  if (maximum>=3) apWrite(0x37,1u<<16);
  if (maximum>=4) apWrite(0x34,1u<<16);
  if (maximum>=5) apWrite(0x33,1u<<16);
  apWrite(8,0);
  apWrite(0xf,0x1ff);
  apSet(t,AP_READY);
  for (;;) {
    // IRQs disabled while checking the queue. STI's one-instruction shadow
    // prevents a wakeup from being lost in the transition into HLT.
    if (!apChange(t,AP_QUEUED,AP_RUNNING)) {
      asm volatile("sti\n hlt\n cli" ::: "memory");
      continue;
    }
    t->function(t->context);
    __atomic_fetch_add(&t->runs,1u,__ATOMIC_RELAXED);
    // Both sides publish before sampling. The store/load pairs cannot
    // both miss each other even when the AP finishes just before HLT.
    __atomic_store_n(&t->state,AP_DONE,__ATOMIC_SEQ_CST);
    if (__atomic_load_n(&apWaiting,__ATOMIC_SEQ_CST)==(U)(t-apThreads)) {
      if (apSend(apThreads[0].id,AP_IPI))
        __atomic_fetch_add(&apSignals,1u,__ATOMIC_RELAXED);
    }
  }
}

// A ticket keeps a worker reserved until the producer observes completion.
// A zero ticket transfers nothing, so callers may run the function locally.
static U smpSubmitTo(U i,ApFunction function,void *context) {
  if (!function || !i || i>=smpOnline) return 0;
  ApThread *t=apThreads+i;
  if (apState(t)!=AP_READY) return 0;
  t->function=function;
  t->context=context;
  apSet(t,AP_QUEUED);
  if (!apSend(t->id,AP_IPI) && apChange(t,AP_QUEUED,AP_REJECTED)) {
    t->function=0;
    t->context=0;
    ++smpFailed;
    return 0;
  }
  return i;
}
static U smpSubmit(ApFunction function,void *context) {
  for (U i=1;i<smpOnline;i++) if (smpSubmitTo(i,function,context)) return i;
  return 0;
}
static int smpCollect(U ticket) {
  if (!ticket || ticket>=smpOnline) return 0;
  ApThread *t=apThreads+ticket;
  if (apState(t)!=AP_DONE) return 0;
  t->function=0;
  t->context=0;
  apSet(t,AP_READY);
  return 1;
}
// Sleep at most once so the input, timer and service queues remain live.
// Firmware can leave the BSP's local APIC software-disabled. Preserve its
// legacy PIT routing and poll in that case, or when called under CLI.
static void smpWait(U ticket) {
  if (!ticket || ticket>=smpOnline) return;
  L flags;
  asm volatile("pushfq\n popq %0":"=r"(flags)::"memory");
  if (!apCanWake || !(flags&512)) { asm volatile("pause"); return; }
  asm volatile("cli":::"memory");
  __atomic_store_n(&apWaiting,ticket,__ATOMIC_SEQ_CST);
  U state=__atomic_load_n(&apThreads[ticket].state,__ATOMIC_SEQ_CST);
  if (state==AP_RUNNING || state==AP_QUEUED) {
    apSleeps++;
    asm volatile("sti\n hlt":::"memory");
  } else asm volatile("sti":::"memory");
  __atomic_store_n(&apWaiting,0u,__ATOMIC_RELEASE);
}
static void smpJoin(U ticket) {
  if (!ticket || ticket>=smpOnline) return;
  L prior=ticks;
  while (!smpCollect(ticket)) {
    if (ticks-prior>=10 && apState(apThreads+ticket)==AP_QUEUED) {
      prior=ticks;
      apSend(apThreads[ticket].id,AP_IPI);
    }
    smpWait(ticket);
  }
}

static int apDelay(U n) {
  L start=ticks;
  for (U j=0;j<5000000;j++) {
    if (ticks-start>=n) return 1;
    asm volatile("pause");
  }
  return 0;
}
static int apHandoffMode(int execute) {
  L *p=pageEntry(apLow,0);
  if (!p || !(*p&1) || (*p&0x000ffffffffff000ULL)!=apLow) return 0;
  *p=apLow|1|(execute?0:PTE_WRITE|nxBit);
  asm volatile("invlpg (%0)"::"r"(apLow):"memory");
  return 1;
}
static int apLaunch(U id) {
  U slot=smpOnline;
  ApThread *t=apThreads+slot;
  L base=(L)newPages(AP_STACK+1,1,PAGE_LIMIT);
  if (!base) return 0;
  L *guard=pageEntry(base,0);
  if (!guard) { dropPages((void *)base); return 0; }
  *guard=0;
  asm volatile("invlpg (%0)"::"r"(base):"memory");
  *t=(ApThread){.id=id,.stack=base};
  ApLaunch *info=(ApLaunch *)(apLow+0x400);
  info->stack=base+(AP_STACK+1)*PAGE_BYTES;
  info->context=(L)t;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  if (!apHandoffMode(1)) return 0;
  // Never reuse this page or stack after a timeout. A tardy AP must not
  // observe the next CPU's handoff record.
  if (!apSend(id,0xc500) || !apDelay(2) || !apSend(id,0x8500)) return 0;
  for (U attempt=0;attempt<2 && apState(t)==AP_OFFLINE;attempt++) {
    if (!apSend(id,0x4600|(U)(apLow>>12)) || !apDelay(2)) return 0;
  }
  L start=ticks;
  for (U j=0;j<3000000 && ticks-start<50 && apState(t)==AP_OFFLINE;j++)
    asm volatile("pause");
  if (apState(t)!=AP_READY || !apHandoffMode(0)) return 0;
  smpOnline++;
  return 1;
}

static void smpStart(void) {
  if (!apLow || apLayout.count<2 || smpOnline!=1 ||
      (L)apCodeEnd-(L)apStartup>1024 || (L)kernelRoot>0xffffffffu || !apDelay(1)) return;
  U a,b,c,d;
  asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
  if (!(d&0x200)) return;
  L base=apMsr(0x1b);
  if (!(base&0x800) || !(base&0x100)) return;
  apExtended=!!(base&0x400);
  if (!apExtended) {
    if ((base&0x000ffffffffff000ULL)!=apLayout.lapic ||
        !mapDevice(apLayout.lapic,PAGE_BYTES)) return;
    apMmio=(volatile U *)apLayout.lapic;
  }
  U self=apIdentity();
  apThreads[0].identity=apThreads[0].id=self;
  apCanWake=!!(apRead(0xf)&0x100) && (apRead(8)&0xf0)<0xf0;
  memset((void *)apLow,0,PAGE_BYTES);
  memcpy((void *)apLow,apStartup,(L)apCodeEnd-(L)apStartup);
  ApLaunch *info=(ApLaunch *)(apLow+0x400);
  *info=(ApLaunch){
    .cr3=(U)(L)kernelRoot, .efer=nxBit?0x900:0x100,
    .limit=sizeof info->segments-1, .base=(U)(L)info->segments,
    .target=(U)(apLow+(L)apLongMode-(L)apStartup), .cs=8, .entry=(L)apRun,
    .segments={0,gdt[1],gdt[2]}
  };
  asm volatile("cli":::"memory");
  setGate(AP_IPI,apInterrupt,0x8e00);
  setGate(255,spurious,0x8e00);
  asm volatile("sti":::"memory");
  for (U j=0;j<apLayout.count && smpOnline<SMP_LIMIT;j++) {
    U id=apLayout.ids[j];
    if (id==self || (!apExtended && id>254)) continue;
    if (!apLaunch(id)) { smpFailed++; break; }
  }
  if (!smpFailed) memset((void *)apLow,0,PAGE_BYTES);
}

// A band can finish in any order. Shared inputs are read-only and the
// caller owns them until every submitted job has been collected.
typedef void (*SmpDraw)(int,int);
typedef struct { SmpDraw draw; int begin,end; } SmpBand;
static void smpDrawBand(void *arg) {
  SmpBand *band=arg;
  band->draw(band->begin,band->end);
}
static void smpRows(int rows,SmpDraw draw) {
  int count=smpOnline;
  if (rows/96<count) count=rows/96;
  if (count<=1) { draw(0,rows); return; }
  SmpBand bands[SMP_LIMIT];
  U tickets[SMP_LIMIT]={0};
  for (int j=1;j<count;j++) {
    bands[j]=(SmpBand){draw,rows*j/count,rows*(j+1)/count};
    tickets[j]=smpSubmit(smpDrawBand,bands+j);
  }
  draw(0,rows/count);
  for (int j=1;j<count;j++) if (!tickets[j]) smpDrawBand(bands+j);
  for (int j=1;j<count;j++) if (tickets[j]) smpJoin(tickets[j]);
}
