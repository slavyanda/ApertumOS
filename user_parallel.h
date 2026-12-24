// A dispatch batch owns one application space per slot and at most one
// slot per AP. The BSP remains the single writer for page tables, process
// lifetime, desktop state and IPC. No lock is held across a user transition.
enum { AP_USER_TIMER=242 };
static UserCpu userWorkers[SMP_LIMIT-1];
static U userApCount,userApSlices,userApFaults,userApTimeouts;

USER_GATE static void userApTimer(void) {
  asm volatile("cmpw $0x1b,8(%rsp)\n jne apInterrupt\n"
               USER_IRQ_ENTER AP_ACK USER_IRQ_BUDGET);
}
USER_GATE static void userIpi(void) {
  asm volatile("cmpw $0x1b,8(%rsp)\n jne apInterrupt\n"
               USER_IRQ_ENTER AP_ACK USER_IRQ_RETURN);
}

static void userApInit(void *arg) {
  UserCpu *cpu=arg;
  U id=1+(U)(cpu-userWorkers);
  if (id>=smpOnline || apIdentity()!=apThreads[id].id) return;
  // Measure this LAPIC against PIT ticks while it is masked. A CPU without
  // a working countdown remains available for bounded kernel jobs only.
  apWrite(0x32,0x10000|AP_USER_TIMER);
  apWrite(0x3e,3); // bus clock divided by 16
  apWrite(0x38,~0u);
  int ok=apDelay(1);
  U start=apRead(0x39);
  ok=ok && apDelay(3);
  U end=apRead(0x39);
  apWrite(0x38,0);
  if (!ok || !end || start<=end || start-end<300) return;
  if (!userCpuInit(cpu)) return;
  cpu->timerUnit=(start-end)/3;
}
static void userParallelInit(void) {
  if (!userReady() || smpOnline<2 || userApCount) return;
  asm volatile("cli":::"memory");
  setGate(AP_IPI,userIpi,0x8e00);
  setGate(AP_USER_TIMER,userApTimer,0x8e00);
  asm volatile("sti":::"memory");
  U tickets[SMP_LIMIT]={0};
  for (U i=1;i<smpOnline;i++)
    tickets[i]=smpSubmitTo(i,userApInit,userWorkers+i-1);
  for (U i=1;i<smpOnline;i++) if (tickets[i]) {
    smpJoin(tickets[i]);
    if (userWorkers[i-1].timerUnit) userApCount++;
  }
}

typedef struct {
  NativeRegs regs;
  UserSpace *space;
  UserCpu *cpu;
  U ticket,budget;
  int trap;
} UserJob;

static void userRemoteEnter(void *arg) {
  UserJob *job=arg;
  UserCpu *cpu=job->cpu;
  if (!cpu->timerUnit || cpu->active || cpu->savedStack ||
      cpu->anchor!=cpu || apIdentity()!=apThreads[1+(cpu-userWorkers)].id) return;
  cpu->active=&job->regs;
  cpu->budget=job->budget;
  apWrite(0x32,0x20000|AP_USER_TIMER); // periodic only while in CPL3
  apWrite(0x38,cpu->timerUnit);
  job->trap=userEnter((L)job->space->root,cpu);
  apWrite(0x32,0x10000|AP_USER_TIMER);
  apWrite(0x38,0);
  cpu->active=0;
}

// Only the BSP submits and retires jobs. An AP cannot be selected again
// until smpJoin consumes the completion, even if it finishes immediately.
static int userRemoteSubmit(UserJob *job,UserSpace *s,NativeRegs regs,U budget) {
  if (!s || !budget || !userApCount || !userReady()) return 0;
  for (U i=1;i<smpOnline;i++) {
    UserCpu *cpu=userWorkers+i-1;
    if (!cpu->timerUnit || apState(apThreads+i)!=AP_READY) continue;
    memcpy(s->root,cpu->map.root,256*sizeof(L));
    *job=(UserJob){.regs=regs,.space=s,.cpu=cpu,.trap=USER_DENIED,.budget=budget};
    job->ticket=smpSubmitTo(i,userRemoteEnter,job);
    if (job->ticket) { ++userApSlices; return 1; }
  }
  return 0;
}
static int userRemoteStart(UserJob *job,UserSpace *s,const A1Exchange *q) {
  return s && userRemoteSubmit(job,s,userPrepare(s,q,sizeof *q),10);
}
static int userRemoteRetire(UserJob *job) {
  smpJoin(job->ticket);
  job->ticket=0;
  int trap=job->trap;
  UserSpace *s=job->space;
  UserCpu *cpu=job->cpu;
  if (cpu->active || cpu->savedStack) return USER_DENIED;
  // A non-present private data page requires the BSP allocator. The AP
  // has reloaded kernel CR3 and cannot touch the process any more. Resume
  // on the BSP after mapping, retaining the remaining quantum.
  if (trap==14 && cpu->budget && job->regs.sp>=userVA(UV_STACK) &&
      job->regs.sp<userVA(UV_STACK+USER_STACK) &&
      userResolve(s,cpu->faultAddress,cpu->faultBits)) {
    userApFaults++;
    trap=userResume(s,&job->regs,cpu->budget);
  }
  if (trap==32) ++userApTimeouts;
  return trap;
}
static int userRemoteFinish(UserJob *job,A1Exchange *q) {
  int trap=userRemoteRetire(job);
  if (!trap) memcpy(q,job->space->data,sizeof *q);
  return trap;
}

static void userRunGroup(U ready,A1Exchange *q,int *result) {
  UserJob jobs[USER_SLOTS]={0};
  U local=ready;
  // Leave the last runnable process on the BSP. Preserve caller order
  // when applying replies even if the last AP finishes first.
  if (userApCount) for (U i=0;i<USER_SLOTS;i++) {
    if (!(ready&(1u<<i)) || !(ready>>(i+1))) continue;
    if (userRemoteStart(jobs+i,userSlots[i],q+i)) local&=~(1u<<i);
  }
  for (U i=0;i<USER_SLOTS;i++) if (local&(1u<<i))
    result[i]=userRun(i,q+i,sizeof *q);
  for (U i=0;i<USER_SLOTS;i++) if (jobs[i].ticket) {
    result[i]=userRemoteFinish(jobs+i,q+i);
    if (result[i]) userReset(i);
  }
}
