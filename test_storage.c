// Memory-backed transport with deterministic request/flush failures. No port I/O.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { PAGE_BYTES=4096, DMA_TOP=1<<20 };
static volatile L ticks;
static U pciRead(U addr) { (void)addr; return ~0u; }
static int mapDevice(L addr, L size) { (void)addr; (void)size; abort(); }
static void *newPages(U n,U a,U limit) { (void)n; (void)a; (void)limit; abort(); }
static U dword(B *p) { U v; memcpy(&v,p,4); return v; }
static L qword(B *p) { L v; memcpy(&v,p,8); return v; }
#include "block.h"
#include "disk_pci.h"

typedef struct { U calls, stop; L next; } Sim;
static int submit(void *ctx, U op, L lba, U count, B *buf) {
  Sim *s=ctx;
  if (++s->calls == s->stop) return 0;
  if (op == BLOCK_FLUSH) {
    assert(!count && !lba && !buf);
    return 1;
  }
  assert(lba == s->next && count > 0 && count <= 8);
  s->next += count;
  if (op == BLOCK_READ) memset(buf,s->calls,count*512);
  return 1;
}
static void blocks(void) {
  B data[17*512];
  Sim s = {.next=100};
  Drive *d=driveAdd("sim",&s,submit,117,8);
  assert(!driveAdd("sim",&s,submit,100,0));
  assert(d && !ambiguousVolume);
  assert(!blockIO(d,100,18,data,0) && !blockIO(d,~0ULL,2,data,1));
  assert(!blockIO(d,0,0,data,1) && !blockIO(d,0,1,0,0) && !s.calls);
  assert(blockIO(d,100,17,data,0) && d->reads==17 && s.calls==3);
  assert(data[0]==1 && data[4096]==2 && data[8192]==3);
  s.next=100;
  assert(blockIO(d,100,17,data,1) && d->writes==17 && d->flushes==1 && s.calls==7);
  s.next=100;
  s.stop=11;
  assert(!blockIO(d,100,17,data,1) && d->failed && d->flushes==1);
  assert(!blockIO(d,100,1,data,0) && s.calls==11);
  driveRemove(d);
  s=(Sim){.next=0,.stop=2};
  d=driveAdd("sim",&s,submit,117,8);
  assert(!blockIO(d,0,17,data,1) && d->writes==8 && !d->flushes);
  systemDrive = d;
  driveRemove(d);
  assert(d->failed && !d->request && driveAdd("sim",&s,submit,117,8)!=d);
  assert(!blockIO(systemDrive,0,1,data,1));
}
static void completions(void) {
  U entries[4*NV_DEPTH] = {0};
  NvQueue q={.cq=entries,.phase=1};
  for (U i=0; i<3*NV_DEPTH; i++) {
    U *e=entries+4*q.head;
    q.tail=(q.tail+1)%NV_DEPTH;
    assert(!nvAdvance(&q,1,i));
    e[2] = (1<<16) | q.tail;
    e[3] = (q.phase<<16) | i;
    assert(nvAdvance(&q,0,i)<0 && nvAdvance(&q,1,i+1)<0);
    e[3] |= (1<<17);
    assert(nvAdvance(&q,1,i)<0);
    e[3] &= ~(1u<<17);
    assert(nvAdvance(&q,1,i)==1);
  }
  assert(!q.phase && !q.head);
}
int main(void) {
  storagePCI();
  assert(!nvCount && !ahciCount);
  B fis[64] = {0};
  ahciFis(fis,0x35,0xabcdef123456ULL,0x234);
  assert(!memcmp(fis,(B[]){0x27,128,0x35,0,0x56,0x34,0x12,64,
                            0xef,0xcd,0xab,0,0x34,2},14));
  blocks();
  completions();
  puts("PASS block limits, transfer/flush failures, removal, SATA FIS and NVMe completions");
}
