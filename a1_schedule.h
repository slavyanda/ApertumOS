#include "a1_engine.h"

enum { A1_QUEUE_SIZE = 8 };
typedef struct { U sender, word; } A1Message;
typedef struct {
  U count;
  A1Message items[A1_QUEUE_SIZE];
} A1Mailbox;

typedef struct {
  U pid, pc, reg[16], key, priority, seed, steps;
#ifndef APERTUM_USER_MODE
  U ram[16384]; // PC Preview and host tests only.
#endif
  L wake; // Deadline when running, remaining sleep ticks while paused.
  int halted, paused;
  A1Mailbox inbox;
  B code[32768];
  char output[6][55];
  U bar[6];
} Process;
static Process proc[APP_END];
static L runtimeClock;
static U a1Quanta, a1Faults;

// All queues are kernel-owned and scoped to live processes. Remove both
// incoming mail and any outstanding messages from the departing sender.
static void a1Disconnect(Process *p) {
  memset(&p->inbox, 0, sizeof p->inbox);
  if (!p->pid) return;
  for (int a = BUILTIN; a < APP_END; a++) {
    A1Mailbox *m = &proc[a].inbox;
    U keep = 0;
    for (U j = 0; j < m->count; j++)
      if (m->items[j].sender != p->pid) m->items[keep++] = m->items[j];
    while (m->count > keep) m->items[--m->count] = (A1Message){0};
  }
}

#ifdef APERTUM_NATIVE
static void nativeRelease(int);
#endif
static inline void releaseProcess(int a) {
  if (a < BUILTIN || a >= APP_END) return;
#ifdef APERTUM_USER_MODE
#ifdef APERTUM_NATIVE
  if (a >= A1_END) nativeRelease(a);
  else
#endif
    userReset(a - BUILTIN);
#endif
  a1Disconnect(&proc[a]);
  memset(&proc[a], 0, sizeof proc[a]);
}

static void processKey(Process *p, U key) {
  if (!p->paused && !p->halted) p->key = key;
}

static void toggleProcessPause(Process *p) {
  if (p->halted) return;
  if (p->paused)
    p->wake += runtimeClock;
  else
    p->wake = p->wake > runtimeClock ? p->wake - runtimeClock : 0;
  p->paused = !p->paused;
}

// Treat all returned bytes as untrusted. No handle, address, wall-clock
// deadline, priority, window or package can be specified by the interpreter.
static int a1ValidReply(const Process *p, const A1Exchange *q, U budget) {
  const Package *pkg = (const Package *)p->code;
  if (q->ticks != (U)runtimeClock || q->budget != budget ||
      q->used > budget || (!q->used && q->status != A1_FAULT) ||
      q->status > A1_CALL || (q->status == A1_MORE && q->used != budget) ||
      q->pc > pkg->count || pkg->count > 2048 ||
      (q->key && q->key != p->key) || q->delay > A1_MAX_SLEEP ||
      (q->delay && q->status != A1_SLEEP))
    return 0;
  if (q->status == A1_EXIT || q->status == A1_SLEEP ||
      q->status == A1_YIELD || q->status == A1_CALL) {
    if (!q->pc) return 0;
    Ins i = ((const Ins *)(pkg + 1))[q->pc - 1];
    if ((q->status == A1_EXIT && i.op != 0) ||
        (q->status == A1_SLEEP && (i.op != 14 || i.k != q->delay)) ||
        (q->status == A1_YIELD && i.op != 23) ||
        (q->status == A1_CALL &&
         (!p->pid || i.op < A1_PID || !a1ValidIns(pkg, i))))
      return 0;
  }
  for (int j = 0; j < 6; j++) {
    if (q->bar[j] > 481) return 0;
    U k = 0;
    while (k < 55 && q->output[j][k]) {
      B c = q->output[j][k++];
      if (c < 32 || c > 126) return 0;
    }
    if (k == 55) return 0;
  }
  return 1;
}

#ifdef APERTUM_NATIVE
static int nativeRecipient(int a);
#endif
// Shared FIFO for both runtimes. Only kernel-selected sender IDs enter it.
// Closing a slot atomically discards both directions before PID reuse.
static U messageSend(Process *from, U target, U word) {
  if (!target || !from->pid || from->halted) return 0;
  for (int a = BUILTIN; a < APP_END; a++) {
    Process *to = proc + a;
    if (!win[a].active || to->halted || to->pid != target) continue;
#ifdef APERTUM_NATIVE
    if (a >= A1_END) {
      if (!nativeRecipient(a)) return 0;
    } else
#endif
    if (!a1HasIPC((const Package *)to->code)) return 0;
    A1Mailbox *m = &to->inbox;
    if (m->count >= A1_QUEUE_SIZE) return 0;
    m->items[m->count++] = (A1Message){from->pid, word};
    return 1;
  }
  return 0;
}

static A1Message messageReceive(Process *p) {
  A1Mailbox *m = &p->inbox;
  if (!m->count) return (A1Message){0};
  A1Message msg = m->items[0];
  for (U j = 1; j < m->count; j++) m->items[j - 1] = m->items[j];
  m->items[--m->count] = (A1Message){0};
  return msg;
}

// Dispatch only after complete reply validation. Re-read the instruction
// from the immutable kernel copy, even for the output register numbers.
static void a1Call(Process *p) {
  const Package *pkg = (const Package *)p->code;
  Ins i = ((const Ins *)(pkg + 1))[p->pc - 1];
  if (i.op == A1_PID) {
    p->reg[i.d] = p->pid;
  } else if (i.op == A1_SEND) {
    p->reg[i.d] = messageSend(p, p->reg[i.r], p->reg[i.x]);
  } else {
    A1Message msg = messageReceive(p);
    p->reg[i.d] = msg.sender;
    p->reg[i.r] = msg.word;
  }
}

// Take a common input snapshot. Only validated replies are applied, in
// ascending slot order, preserving FIFO semantics across AP completions.
static int schedule(void) {
#ifdef APERTUM_NATIVE
  enum { SLOTS=A1_END-BUILTIN };
#else
  enum { SLOTS=APP_END-BUILTIN };
#endif
  _Static_assert(SLOTS>0 && SLOTS<=31,"A1 scheduling mask");
  int dirty=0;
  U ready=0,invalid=0;
  for (int i=0;i<SLOTS;i++) {
    int a=BUILTIN+i;
    Process *p=proc+a;
    if (!win[a].active || p->halted || p->paused || p->wake>runtimeClock) continue;
    if (!p->priority || p->priority>4) invalid|=1u<<i;
    else ready|=1u<<i;
  }
  if (!(ready|invalid)) return 0;
  A1Exchange batch[SLOTS];
  int result[SLOTS]={0};
  for (int i=0;i<SLOTS;i++) if (ready&(1u<<i)) {
    Process *p=proc+BUILTIN+i;
    A1Exchange *q=batch+i;
    *q=(A1Exchange){.ticks=(U)runtimeClock,.budget=p->priority*256,
                    .pc=p->pc,.key=p->key,.seed=p->seed};
    memcpy(q->reg,p->reg,sizeof q->reg);
    memcpy(q->output,p->output,sizeof q->output);
    memcpy(q->bar,p->bar,sizeof q->bar);
#ifndef APERTUM_USER_MODE
    a1Step(q,p->ram,(const Package *)p->code);
#elif !defined(APERTUM_PARALLEL)
    result[i]=userRun(i,q,sizeof *q);
#endif
  }
#ifdef APERTUM_PARALLEL
  _Static_assert(SLOTS==USER_SLOTS,"one CR3 owner per A1 slot");
  userRunGroup(ready,batch,result);
#endif
  for (int i=0;i<SLOTS;i++) {
    int a=BUILTIN+i;
    Process *p=proc+a;
    if (invalid&(1u<<i)) goto faulted;
    if (!(ready&(1u<<i))) continue;
    A1Exchange q=batch[i];
    if (result[i] || !a1ValidReply(p,&q,p->priority*256)) goto faulted;
    p->steps += q.used;
    if (q.status == A1_FAULT) goto faulted;
    a1Quanta++;
    if (q.status == A1_EXIT) {
      closeApp(a);
      dirty = 1;
      continue;
    }
    p->pc = q.pc;
    p->key = q.key;
    p->seed = q.seed;
    memcpy(p->reg, q.reg, sizeof p->reg);
    if (q.status == A1_CALL) a1Call(p);
    if (q.status == A1_SLEEP) p->wake = runtimeClock + q.delay;
    for (int j = 0; j < 6; j++) {
      if (p->bar[j] != q.bar[j] ||
          memcmp(p->output[j], q.output[j], sizeof p->output[j])) {
        p->bar[j] = q.bar[j];
        copy(p->output[j], q.output[j]);
        dirty = 1;
      }
    }
    continue;

  faulted:
#ifdef APERTUM_USER_MODE
    userReset(a - BUILTIN);
#endif
    a1Disconnect(p);
    a1Faults++;
    p->halted = 1;
    dirty = 1;
  }
  return dirty;
}
