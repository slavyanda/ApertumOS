// Test the privileged scheduler interface with simulated private address
// spaces. On ELF x86-64, -DA1_PIC exercises the exact code embedded in Native.
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "a1_engine.h"

#ifdef A1_PIC
__asm__(".pushsection .text\n"
        ".p2align 4\n"
        ".globl testEntry\n"
        "testEntry:\n .incbin \"a1_user.bin\"\n .popsection");
extern __attribute__((ms_abi)) void testEntry(A1Exchange *, U *, const Package *);
#else
#define testEntry a1Step
#endif

#define APERTUM_USER_MODE
enum { BUILTIN = 2, FIRST = BUILTIN, SECOND, APP_END };
static struct { int active; } win[APP_END];
static struct {
  U ram[16384];
  _Alignas(8) B code[32768];
  int loaded;
} space[APP_END - BUILTIN];
static void closeApp(int id);
static void copy(char *dst, const char *src) { strcpy(dst, src); }
static void userReset(int slot) {
  assert((U)slot < APP_END - BUILTIN);
  memset(&space[slot], 0, sizeof space[slot]);
}

enum {
  NORMAL, TRAP, TICK, BUDGET, USED, STATUS, PC, KEY, BAR, LONG, CONTROL,
  DELAY, EARLY, NO_EXIT, NO_YIELD, NO_SLEEP, NO_CALL, TEST_END
};
static U mode;
static int userRun(int slot, void *data, U n) {
  assert((U)slot < APP_END - BUILTIN && space[slot].loaded);
  assert(n == sizeof(A1Exchange));
  A1Exchange *q = data;
  testEntry(q, space[slot].ram, (const Package *)space[slot].code);
  if (!slot) switch (mode) {
    case TRAP: return 14;
    case TICK: q->ticks++; break;
    case BUDGET: q->budget++; break;
    case USED: q->used++; break;
    case STATUS: q->status = ~0u; break;
    case PC: q->pc = ~0u; break;
    case KEY: q->key = 'q'; break;
    case BAR: q->bar[5] = 482; break;
    case LONG: memset(q->output[5], 'z', 55); break;
    case CONTROL: q->output[0][0] = 1; break;
    case DELAY: q->delay = ~0u; break;
    case EARLY: q->used--; break;
    case NO_EXIT: q->status = A1_EXIT; q->pc = 1; break;
    case NO_YIELD: q->status = A1_YIELD; q->pc = 1; break;
    case NO_CALL: q->status = A1_CALL; q->pc = 1; break;
    case NO_SLEEP: q->status = A1_SLEEP; q->pc = 1; break;
  }
  return 0;
}
#include "a1_schedule.h"

static void closeApp(int id) {
  releaseProcess(id);
  win[id].active = 0;
}

static Process *load(int a, const Ins *ins, U count, const char *text) {
  releaseProcess(a);
  Process *p = proc + a;
  Package *pkg = (Package *)p->code;
  pkg->count = count;
  pkg->size = 256 + count * 8;
  memcpy(pkg + 1, ins, count * 8);
  if (text) {
    strcpy((char *)p->code + pkg->size, text);
    pkg->size += strlen(text) + 1;
  }
  int slot = a - BUILTIN;
  memcpy(space[slot].code, p->code, pkg->size);
  space[slot].loaded = 1;
  p->pid = 20 + slot;
  p->priority = 4;
  win[a].active = 1;
  return p;
}

static void testInstructions(void) {
  const Ins code[] = {
    {1, 0, 0, 0, 17}, {1, 1, 0, 0, 3}, {2, 2, 0, 1, 0},
    {3, 3, 0, 1, 0}, {4, 4, 0, 1, 0}, {5, 5, 0, 1, 0},
    {6, 6, 0, 1, 0}, {7, 7, 0, 0, 0}, {8, 7, 0, 0, ~0u},
    {1, 8, 0, 0, 16383}, {19, 3, 8, 0, 0}, {20, 9, 8, 0, 0},
    {10, 10, 0, 0, 14}, {0}, {11, 1, 0, 0, 16}, {0},
    {12, 0, 0, 17, 18}, {0}, {13, 10, 0, 0, 0},
    {15, 5, 0, 0, 256 + 29 * 8}, {16, 1, 7, 0, 0}, {17, 2, 1, 0, 6},
    {18, 11, 0, 0, 100}, {22, 12, 0, 0, 0}, {14, 0, 0, 0, 3},
    {21, 0, 0, 0, 0}, {23, 0, 0, 0, 0}, {9, 0, 0, 0, 28}, {0}
  };
  Process *p = load(FIRST, code, sizeof code / sizeof *code, "Hello");
  runtimeClock = 100;
  processKey(p, 'A');
  assert(schedule());
  assert(p->pid == 20 && p->steps == 22 && p->pc == 25 && p->wake == 103);
  U expected[] = {17, 3, 20, 14, 51, 5, 2, 16, 16383, 14, 'A',
                  (1013904223 >> 8) % 100, 100};
  assert(!memcmp(p->reg, expected, sizeof expected));
  assert(space[0].ram[16383] == 14 && !p->key && !p->halted);
  assert(!strcmp(p->output[5], "Hello") && !strcmp(p->output[1], "16"));
  assert(p->bar[2] == 241 && !schedule());
  runtimeClock = 103;
  assert(schedule() && p->pc == 27 && !p->output[5][0] && !p->bar[2]);
  assert(schedule() && !win[FIRST].active && !p->pid && !space[0].loaded);
  assert(!space[0].ram[16383] && a1Quanta == 3 && !a1Faults);
}

static void testRejection(void) {
  const Ins spin[] = {{8, 0, 0, 0, 1}, {9, 0, 0, 0, 0}};
  Process *other = load(SECOND, spin, 2, NULL);
  space[1].ram[123] = 567;
  for (mode = TRAP; mode < TEST_END; mode++) {
    Process *p = load(FIRST, spin, 2, NULL);
    toggleProcessPause(p);
    toggleProcessPause(p);
    assert(schedule());
    assert(p->halted && p->pid == 20 && p->priority == 4 && !p->steps);
    assert(!p->reg[0] && !p->pc && !p->key && !p->bar[5] && !p->output[0][0]);
    assert(!space[0].loaded && !memcmp((Package *)p->code + 1, spin, sizeof spin));
    assert(win[FIRST].active && !other->halted && other->reg[0] == 512 * mode);
    assert(other->pid == 21 && space[1].ram[123] == 567 && a1Faults == mode);
  }
  mode = NORMAL;
  closeApp(FIRST);
  closeApp(SECOND);
}

static void testBounds(void) {
  const Ins bad[] = {
    {24, 0, 0, 0, 0}, {1, 16, 0, 0, 0}, {7, 0, 255, 0, 0},
    {2, 0, 0, 16, 0}, {5, 0, 1, 2, 0}, {6, 0, 1, 2, 0},
    {9, 0, 0, 0, 1}, {14, 0, 0, 0, A1_MAX_SLEEP + 1},
    {15, 6, 0, 0, 264}, {15, 0, 0, 0, 263}, {15, 0, 0, 0, 266},
    {17, 0, 0, 0, 0}, {18, 0, 0, 0, 0}, {19, 0, 1, 0, 0},
    {20, 0, 1, 0, 0}
  };
  for (U j = 0; j < sizeof bad / sizeof *bad; j++) {
    Process *p = load(FIRST, &bad[j], 1, "x");
    p->reg[1] = 16384;
    assert(schedule() && p->halted && p->steps == 1 && !space[0].loaded);
  }
  Ins text = {15, 0, 0, 0, 264};
  char s[56];
  memset(s, 'A', 55);
  s[55] = 0;
  load(FIRST, &text, 1, s);
  Package *pkg = (Package *)space[0].code;
  A1Exchange q = {.budget = 1};
  testEntry(&q, space[0].ram, pkg);
  assert(q.status == A1_FAULT);
  space[0].code[264 + 54] = 0;
  q.pc = 0;
  testEntry(&q, space[0].ram, pkg);
  assert(q.status == A1_MORE && strlen(q.output[0]) == 54);
  pkg->size = 264 + 54; // Terminator outside the actual package.
  q.pc = 0;
  testEntry(&q, space[0].ram, pkg);
  assert(q.status == A1_FAULT);
  pkg->size = 32769;
  q.pc = 0;
  testEntry(&q, space[0].ram, pkg);
  assert(q.status == A1_FAULT && !q.used);
  pkg->size = 32768;
  q.budget = A1_MAX_STEPS + 1;
  testEntry(&q, space[0].ram, pkg);
  assert(q.status == A1_FAULT && !q.used);
  q.budget = 1;
  pkg->count = ~0u;
  testEntry(&q, space[0].ram, pkg);
  assert(q.status == A1_FAULT && !q.used);
}

static Process *loadIPC(int a, const Ins *ins, U count) {
  Process *p = load(a, ins, count, NULL);
  Package *pkg = (Package *)p->code;
  pkg->minOS = 51;
  pkg->rights = 3;
  memcpy(space[a - BUILTIN].code, pkg, pkg->size);
  return p;
}

static void testIPC(void) {
  const Ins send[] = {{A1_SEND, 0, 1, 2, 0}, {9, 0, 0, 0, 0}};
  const Ins recv[] = {{A1_RECV, 0, 1, 0, 0}, {9, 0, 0, 0, 0}};
  const Ins self[] = {
    {A1_PID, 1, 0, 0, 0}, {1, 2, 0, 0, 42}, {A1_SEND, 2, 1, 2, 0},
    {A1_RECV, 3, 4, 0, 0}, {0}
  };
  Process *a = loadIPC(FIRST, self, 5);
  schedule();
  assert(a->reg[1] == a->pid && a->pc == 1 && a->steps == 1);
  schedule();
  assert(a->reg[2] == 1 && a->inbox.count == 1);
  schedule();
  assert(a->reg[3] == a->pid && a->reg[4] == 42 && !a->inbox.count);
  schedule();
  assert(!win[FIRST].active);

  a = loadIPC(FIRST, send, 2);
  Process *b = loadIPC(SECOND, recv, 2);
  toggleProcessPause(b);
  a->reg[1] = b->pid;
  for (U j = 0; j < A1_QUEUE_SIZE; j++) {
    a->reg[2] = j ? j : ~0u;
    schedule();
    assert(a->reg[0] == 1 && b->inbox.count == j + 1);
  }
  schedule();
  assert(!a->reg[0] && b->inbox.count == A1_QUEUE_SIZE);
  toggleProcessPause(a);
  toggleProcessPause(b);
  for (U j = 0; j < A1_QUEUE_SIZE; j++) {
    schedule();
    assert(b->reg[0] == a->pid && b->reg[1] == (j ? j : ~0u));
  }
  schedule();
  assert(!b->reg[0] && !b->reg[1] && !b->inbox.count);
  toggleProcessPause(a);
  a->reg[2] = 0;
  schedule();
  assert(b->reg[0] == a->pid && !b->reg[1]); // Zero is also a valid payload.

  toggleProcessPause(b);
  schedule();
  assert(b->inbox.count == 1);
  mode = TRAP;
  schedule();
  mode = NORMAL;
  assert(a->halted && !b->inbox.count);
  a = loadIPC(FIRST, send, 2);
  a->reg[1] = b->pid;
  schedule();
  assert(b->inbox.count == 1);
  closeApp(FIRST);
  assert(!b->inbox.count);
  a = loadIPC(FIRST, send, 2);
  a->reg[1] = b->pid;
  schedule();
  closeApp(SECOND);
  assert(!b->inbox.count);
  schedule();
  assert(!a->reg[0]); // Closed destination.
  b = load(SECOND, (Ins[]){{9, 0, 0, 0, 0}}, 1, NULL);
  a->reg[1] = b->pid;
  schedule();
  assert(!a->reg[0] && !b->inbox.count); // Old package without IPC.
  closeApp(SECOND);
  a = load(FIRST, send, 2, NULL);
  schedule();
  assert(a->halted);
  a = loadIPC(FIRST, (Ins[]){{A1_SEND, 0, 1, 16, 0}}, 1);
  schedule();
  assert(a->halted);
  a = loadIPC(FIRST, (Ins[]){{A1_RECV, 1, 1, 0, 0}}, 1);
  schedule();
  assert(a->halted);
}

int main(void) {
  testInstructions();
  testRejection();
  testBounds();
  testIPC();
  puts("PASS A1 instruction set, slot lifetime, bounds, hostile replies, IPC");
}
