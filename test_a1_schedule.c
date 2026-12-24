// Exercise the native interpreter with a busy guest, a sleeping guest and
// a faulted guest. Only the window table and close callback are simulated.
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { BUILTIN=1, BUSY=BUILTIN, SLEEPER, FAILED, APP_END };
static struct { int active; } win[APP_END];
static void closeApp(int id) { win[id].active=0; }
static void copy(char *dst,const char *src) { strcpy(dst,src); }
#include "a1_schedule.h"

static Process *load(int id,const Ins *code,U count) {
  Process *p=&proc[id];
  memset(p,0,sizeof *p);
  Package *pkg=(Package *)p->code;
  pkg->count=count;
  pkg->size=sizeof *pkg + count*sizeof *code;
  memcpy(pkg+1,code,count*sizeof *code);
  win[id].active=1;
  p->priority=1;
  return p;
}

int main(void) {
  const Ins spin[]={{.op=8,.k=1},{.op=9}};
  const Ins sleep[]={{.op=14,.k=30},{.op=13,.d=2},{.op=23},{.op=0}};
  const Ins bad[]={{.op=5}}; // division by zero
  Process *busy=load(BUSY,spin,2), *other=load(SLEEPER,sleep,4);
  Process *fault=load(FAILED,bad,1);
  runtimeClock=100;
  assert(schedule());
  assert(fault->halted && other->wake==130 && busy->reg[0]==128);
  toggleProcessPause(fault);
  processKey(fault,'a');
  assert(!fault->paused && !fault->key);

  runtimeClock=110;
  toggleProcessPause(other);
  assert(other->paused && other->wake==20);
  processKey(other,'q');
  runtimeClock=5000;
  schedule();
  assert(!other->key && other->steps==1 && other->pc==1 && busy->reg[0]==256);
  toggleProcessPause(other);
  toggleProcessPause(busy);
  assert(!other->paused && other->wake==5020);
  processKey(other,'x');
  runtimeClock=5019;
  schedule();
  assert(other->steps==1 && busy->steps==512);
  toggleProcessPause(other);
  runtimeClock=9000;
  toggleProcessPause(other);
  assert(other->wake==9001);
  runtimeClock++;
  schedule();
  assert(other->reg[2]=='x' && !other->key && other->pc==3);
  assert(busy->reg[0]==256 && busy->steps==512 && fault->steps==1);
  toggleProcessPause(busy);
  assert(schedule());
  assert(!win[SLEEPER].active && busy->reg[0]==384 && busy->steps==768);
  puts("PASS independent A1 pause, resume, sleep remainder, input, fault and exit");
}
