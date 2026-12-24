// QEMU-only EFI test. Built in a temporary directory by smp_test.py.
// Worker scheduler with the same APIC and startup path as the desktop.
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
void *memmove(void *p, const void *q, L n) {
  B *a = p;
  const B *b = q;
  if ((L)a < (L)b)
    return memcpy(p, q, n);
  while (n) {
    n--;
    a[n] = b[n];
  }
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
#define APERTUM_SMP
typedef L (*Fn)(void *, ...);
#include "acpi.h"
#include "smp_boot.h"
#include "smp.h"
#include "user_mode.h"
#define APERTUM_PARALLEL
#include "user_parallel.h"
#include "native_space.h"
NATIVE_EMBED(probe);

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
    report(" MADT "); number(apLayout.available);
    report(" low "); number(apLow);
    report(" online "); number(smpOnline);
    report(" failures "); number(smpFailed);
  }
  report("\n");
  out(0x501, line ? 0x11 : 0x10);
  for (;;) asm volatile("cli\n hlt");
}
#define CHECK(test) do { if (!(test)) finish(__LINE__); } while (0)

typedef struct {
  U id, next, seen;
} Work;
static volatile U joined,release;
static void waitGroup(void *arg) {
  Work *w=arg;
  w->id=apIdentity();
  __atomic_fetch_add(&joined,1,__ATOMIC_RELEASE);
  while (!__atomic_load_n(&release,__ATOMIC_ACQUIRE)) asm volatile("pause");
  w->seen=1;
}
static U compute(U n) {
  U v=n;
  for (int i=0;i<4000;i++) v=v*1664525u+1013904223u;
  return v;
}
static void run(void *arg) {
  Work *w=arg;
  w->seen=compute(w->next);
}

#include "test_gate_efi.h"
static void nativeParallelCheck(void) {
  static NativeTask tasks[NATIVE_BATCH];
  int traps[NATIVE_BATCH]={0};
  U all=(1u<<NATIVE_BATCH)-1u,start=frameFree;
  U initial=nativeApSlices;
  for (U i=0;i<NATIVE_BATCH;i++) {
    CHECK(nativeStart(tasks+i,NATIVE_IMAGE(probe)));
    *(U *)tasks[i].space->package=i;
    CHECK(!userBacking(tasks[i].space,UV_RAM));
  }
  nativeRunGroup(tasks,all,traps,10);
  CHECK(nativeApSlices==initial+userApCount);
  for (U i=0;i<NATIVE_BATCH;i++) {
    U *q=(U *)tasks[i].space->data;
    CHECK(traps[i]==NATIVE_CALL && q[0]=='a'+(i&7));
    CHECK(!q[7] && q[8]==0x1f80 && q[9]==0x37f);
    q[1]=1;
    q[2]=i+100;
  }
  nativeRunGroup(tasks,all,traps,1);
  CHECK(nativeApSwitches==userApCount);
  for (U i=0;i<NATIVE_BATCH;i++) {
    U *q=(U *)tasks[i].space->data;
    CHECK(traps[i]==NATIVE_QUANTUM && tasks[i].preemptions==1);
    q[1]=0;
    q[3]=i<4?i+1:0;
  }
  // Alternate a sparse mask and local-only resumption. Jobs change CPU
  // with registers and the private user stack still live.
  nativeRunGroup(tasks,all&~1u,traps,10);
  CHECK(traps[0]==NATIVE_QUANTUM);
  nativeRunGroup(tasks,1,traps,10);
  for (U i=0;i<NATIVE_BATCH;i++) {
    CHECK(traps[i]==NATIVE_CALL && tasks[i].calls==2);
    U *q=(U *)tasks[i].space->data;
    CHECK(q[0]==2*i+100);
    CHECK(q[4]==(0x5a000000u|i) && q[5]==(0x1f80|((i&3)<<13)));
    CHECK(q[6]==q[4] && q[10]==2*i+1);
    CHECK(*(U *)userBacking(tasks[i].space,UV_RAM)==2*i+100);
    for (U j=0;j<i;j++)
      CHECK(userBacking(tasks[i].space,UV_RAM)!=userBacking(tasks[j].space,UV_RAM));
  }
  nativeRunGroup(tasks,all,traps,10);
  CHECK(traps[0]==6 && traps[1]==14 && traps[2]==14 && traps[3]==USER_DENIED);
  for (U i=4;i<NATIVE_BATCH;i++) CHECK(!traps[i]);
  for (U i=0;i<NATIVE_BATCH;i++) nativeDrop(tasks+i);
  CHECK(!demandLive && start==frameFree && !userSavedStack && !nativeActive);
  for (U i=1;i<smpOnline;i++) {
    UserCpu *c=userWorkers+i-1;
    CHECK(!c->savedStack && !c->active && c->anchor==c);
  }
  CHECK(memoryCheck());
  report("PASS native simultaneous rounds, timer preemptions, migration and clean fault teardown, tasks ");
  number(NATIVE_BATCH); report(" AP calls "); number(nativeApSlices-initial); report("\n");
}

static void heapParallel(void) {
  static NativeTask tasks[NATIVE_BATCH];
  int traps[NATIVE_BATCH];
  U all=(1u<<NATIVE_BATCH)-1u,start=frameFree;
  ApMemory regions[NATIVE_BATCH];
  CHECK(!vmPages && !vmResident && !frameHeld && !vmHeaps);
  for (U j=0;j<NATIVE_BATCH;j++) {
    NativeTask *t=tasks+j;
    CHECK(nativeStart(t,NATIVE_IMAGE(probe)));
    *(U *)t->space->package=j;
    CHECK(vmAllocate(t->space,j,514,regions+j)==AP_OK);
    CHECK(regions[j].page==AHM_FIRST && regions[j].pages==514);
    U *q=(U *)t->space->data;
    q[11]=regions[j].page;
    q[12]=regions[j].pages;
  }
  CHECK(frameHeld==NATIVE_BATCH*514 && !vmResident);
  nativeRunGroup(tasks,all,traps,10);
  U leaves[NATIVE_BATCH];
  for (U j=0;j<NATIVE_BATCH;j++) {
    UserSpace *s=tasks[j].space;
    U *q=(U *)s->data;
    CHECK(traps[j]==NATIVE_CALL && q[13]==0x5400000d+2*j);
    CHECK(vmHeap(s)->tables==2 && vmHeap(s)->resident==2);
    leaves[j]=(U)(vmTable(s,1)[1]>>12);
    for (U k=0;k<j;k++) CHECK(leaves[k]!=leaves[j]);
    CHECK((vmTable(s,1)[1]&(nxBit|7))==(nxBit|7));
  }
  CHECK(vmResident==NATIVE_BATCH*2 && frameHeld==NATIVE_BATCH*512);
  for (U j=0;j<NATIVE_BATCH;j++) {
    if (j==1 || j==2 || j==5) continue;
    UserSpace *s=tasks[j].space;
    ApCall q={.op=j==3?AP_HEAP_FREE:j==4?AP_HEAP_RESET:AP_HEAP_SEAL,.arg={regions[j].token}};
    CHECK(vmCall(s,j,&q)==AP_OK);
    if (j==3) CHECK(!s->pd[1] && !s->pd[2]);
    else if (j==4) CHECK(!vmTable(s,1)[1] && vmOwned(s)==3);
    else CHECK(!(vmTable(s,1)[1]&2));
  }
  nativeRunGroup(tasks,all,traps,10);
  for (U j=0;j<NATIVE_BATCH;j++) {
    U *q=(U *)tasks[j].space->data;
    if (j<=6 && j!=4) CHECK(traps[j]==14);
    else CHECK(traps[j]==NATIVE_CALL && q[14]==(j==4?0:0x5400000d+2*j));
    nativeDrop(tasks+j);
  }
  CHECK(!vmPages && !vmResident && !frameHeld && !vmHeaps && frameFree==start);
  CHECK(memoryCheck());
  report("PASS private heap 12 tasks, two PTs each, guards, NX, seal, reset and release\n");
}

static void parallel(void) {
  userParallelInit();
  CHECK(userApCount==smpOnline-1);
  checkGate(&userBsp);
  for (U j=0;j<userApCount;j++) {
    UserCpu *c=userWorkers+j;
    checkGate(c);
    CHECK(!testWalk(c->map.root,(L)&userBsp));
    CHECK(!testWalk(userBsp.map.root,(L)c));
    CHECK(!testWalk(c->map.root,apThreads[j+1].stack+4096));
    if (apMmio) CHECK(!testWalk(c->map.root,(L)apMmio));
    for (U k=0;k<userApCount;k++) if (k!=j)
      CHECK(!testWalk(c->map.root,(L)(userWorkers+k)));
  }
  report("PASS disjoint CPU entry stacks and protected supervisor gates\n");
  U start=frameFree;
  struct { Package package; Ins code[4]; } p = {
    .package={.size=sizeof p,.count=4},
    .code={{20,1,0,0,0},{8,1,0,0,1},{19,1,0,0,0},{9,0,0,0,0}}
  };
  A1Exchange q[USER_SLOTS]={0};
  int result[USER_SLOTS]={0};
  for (U i=0;i<USER_SLOTS;i++) {
    p.code[1].k=i+1;
    CHECK(userLoad(i,&p,sizeof p));
    q[i].budget=1024;
  }
  L begin=ticks;
  for (U pass=1;pass<=256;pass++) {
    userRunGroup(15,q,result);
    for (U i=0;i<USER_SLOTS;i++) {
      CHECK(!result[i] && q[i].used==1024 && q[i].status==A1_MORE);
      CHECK(q[i].reg[1]==pass*(i+1)*256);
      CHECK(*(U *)userBacking(userSlots[i],UV_RAM)==q[i].reg[1]);
      for (U j=0;j<i;j++)
        CHECK(userBacking(userSlots[i],UV_RAM)!=userBacking(userSlots[j],UV_RAM));
    }
  }
  L duration=ticks-begin;
  report("A1 batch calls 1024 instructions 1048576 PIT ticks "); number(duration); report("\n");
  U workers=userApCount<3?userApCount:3;
  CHECK(userApSlices==workers*256 && userApFaults==workers);
  report("CPL3 CPUs "); number(userApCount+1);
  report(" AP quanta "); number(userApSlices);
  report(" remote first touches "); number(userApFaults); report("\n");
  for (U i=0;i<USER_SLOTS;i++) userReset(i);
  CHECK(!demandLive && start==frameFree);
  // A local timer must preempt even if the worker has no more data faults.
  // Simultaneously exercise a denied port I/O, a write to the read-only
  // package and a successful private update on the BSP.
  B *text=newPages(3,1,PAGE_LIMIT);
  CHECK(text);
  B *second=text+PAGE_BYTES,*third=second+PAGE_BYTES;
  text[0]=0xeb; text[1]=0xfe;
  second[0]=0xe4; second[1]=0x80; second[2]=0xc3;
  third[0]=0x41; third[1]=0xc6; third[2]=0; third[3]=0; third[4]=0xc3;
  for (int i=0;i<3;i++) {
    userSlots[i]=userCreate(text+i*PAGE_BYTES,1);
    CHECK(userSlots[i]);
  }
  CHECK(userLoad(3,&p,sizeof p));
  userRunGroup(15,q,result);
  CHECK(result[0]==32 && result[1]==13 && result[2]==14 && !result[3]);
  CHECK(!userSlots[0] && !userSlots[1] && !userSlots[2] && userSlots[3]);
  CHECK(q[3].reg[1]==1024 && userApTimeouts==(smpOnline>1));
  CHECK(dropPages(text));
  userReset(3);
  CHECK(!demandLive && start==frameFree && !userSavedStack && !nativeActive);
  for (U i=1;i<smpOnline;i++) {
    UserCpu *c=userWorkers+i-1;
    CHECK(!c->savedStack && !c->active && c->anchor==c);
  }
  CHECK(memoryCheck());
  report("PASS private CR3, AP TSS, guards, timer deadline, cleanup\n");
  nativeParallelCheck();
  heapParallel();
}

static void kernel(void) {
  timer_init();
  userInit();
  CHECK(userSelfTest());
  report("MADT "); number(apLayout.available); report(" low "); number(apLow); report("\n");
  smpStart();
  CHECK(memoryCheck());
  CHECK(smpOnline==EXPECTED && !smpFailed);
  CHECK(!smpCollect(0) && !smpCollect(smpOnline));
  if (smpOnline==1) {
    CHECK(!smpSubmit(run,0));
    parallel();
    report("PASS SMP 1 single-core fallback");
    finish(0);
  }
  Work work[SMP_LIMIT]={0};
  U tickets[SMP_LIMIT]={0},free=frameFree;
  for (U j=1;j<smpOnline;j++) {
    tickets[j]=smpSubmit(waitGroup,work+j);
    CHECK(tickets[j]==j);
  }
  CHECK(!smpSubmit(waitGroup,work));
  L start=ticks;
  while (__atomic_load_n(&joined,__ATOMIC_ACQUIRE)!=smpOnline-1) {
    CHECK(ticks-start<400);
    asm volatile("pause");
  }
  __atomic_store_n(&release,1,__ATOMIC_RELEASE);
  for (U j=1;j<smpOnline;j++) {
    smpJoin(tickets[j]);
    CHECK(work[j].seen==1 && work[j].id==apThreads[j].id && work[j].id!=apIdentity());
    CHECK(!smpCollect(tickets[j]));
    CHECK(!*pageEntry(apThreads[j].stack,0));
    for (U k=1;k<j;k++) CHECK(work[j].id!=work[k].id);
  }
  for (U pass=0;pass<128;pass++) {
    for (U j=1;j<smpOnline;j++) {
      work[j]=(Work){.next=pass*100+j};
      tickets[j]=smpSubmit(run,work+j);
      CHECK(tickets[j]==j);
    }
    for (U j=smpOnline-1;j;j--) {
      smpJoin(tickets[j]);
      CHECK(work[j].seen==compute(work[j].next));
    }
  }
  CHECK(frameFree==free && memoryCheck());
  report("BSP wait enabled "); number(apCanWake);
  report(" sleeps "); number(apSleeps); report(" signals "); number(__atomic_load_n(&apSignals,__ATOMIC_RELAXED));
  report("\n");
  CHECK(!apWaiting);
  if (apCanWake) CHECK(apSleeps && __atomic_load_n(&apSignals,__ATOMIC_RELAXED));
  for (U j=1;j<smpOnline;j++) {
    CHECK(apThreads[j].runs==129);
    report("APIC "); number(apThreads[j].id);
    report(" jobs "); number(apThreads[j].runs); report("\n");
  }
  parallel();
  report("PASS SMP "); number(smpOnline); report(" AP startup, simultaneous dispatch, IPI, HLT, teardown");
  finish(0);
}

static B map[512*1024] __attribute__((aligned(8)));
L boot(void *image, void *table) {
  Fn *bs = *(Fn **)((B *)table + 96);
  powerInit(table);
  apReserve(bs);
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
