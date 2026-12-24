#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int U;
typedef unsigned long long L;
#include "user_gate.h"
static GateTables maps[2];

static L inspect(GateTables *m,L page) {
  L *table=m->root;
  for (int shift=39;shift>=21;shift-=9) {
    L entry=table[(page>>shift)&511];
    if (!entry) return 0;
    assert((entry&4095)==3);
    table=(L *)(entry&~4095ULL);
    assert((L)table>=(L)m->tables && (L)table<(L)(m->tables+m->used));
  }
  return table[(page>>12)&511];
}
int main(void) {
  const L nx=1ULL<<63,code=0x200000,idt=0x20000123000ULL;
  // Cross two PDEs with the entry stack. Share no writable CPU page.
  L bases[]={0x3ffff000,0x2ffffff000ULL};
  for (int j=0;j<2;j++) {
    GateTables *m=maps+j;
    L cpu=bases[j];
    assert(gateBuild(m,code,idt,cpu) && m->leaves==5 && m->used<=15);
    assert(inspect(m,code)==(code|1) && inspect(m,idt)==(idt|nx|1));
    for (U i=0;i<3;i++) {
      L page=cpu+4096*i;
      assert(inspect(m,page)==(page|nx|3));
      assert(!inspect(m,bases[1-j]+4096*i));
    }
    for (U i=0;i<256;i++) assert(!m->root[256+i]);
    for (L page=0;page<(1ULL<<32);page+=4096)
      if (page!=code && page-cpu>=3*4096) assert(!inspect(m,page));
    assert(!gateAdd(m,0x3000,0));
    assert(!gateBuild(m,code,idt,cpu+1));
    assert(!gateBuild(m,code,code,cpu));
    assert(!gateBuild(m,code,idt,(1ULL<<47)-4096));
    assert(!gateBuild(m,0,idt,cpu));
    memset(m,0,sizeof *m);
    assert(!gateAdd(m,code,4));
    assert(gateAdd(m,code,0));
    assert(!gateAdd(m,code,2));
    m->used=GATE_TABLES;
    assert(!gateAdd(m,idt,0));
  }
  puts("PASS isolated IDT, RX transition, per-CPU RW-NX, mixed page boundaries, empty low memory");
}
