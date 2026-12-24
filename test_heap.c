#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "pages.h"
#include "native/api.h"
enum { PTE_WRITE=2, USER_PTE=5 };
static L nxBit=1ULL<<63;
typedef struct { L pd[512]; } UserSpace;
static U failAt,calls;
static void *take(U n,U a,U ceiling) {
  if (++calls==failAt) return 0;
  return newPages(n,a,ceiling);
}
#define newPages take
#include "user_heap.h"
#undef newPages
static UserSpace space[4];
static ApCall q;
static U initial,seed=34512532;
static U rng(void) {
  seed^=seed<<13;
  seed^=seed>>17;
  seed^=seed<<5;
  return seed;
}
static U run(U s,U op,U a) {
  q=(ApCall){.op=op,.arg={a}};
  return vmCall(space+s,s==3?31:0,&q);
}
static ApMemory allocate(U s,U pages) {
  assert(run(s,AP_HEAP_ALLOC,pages)==AP_OK && q.bytes==sizeof(ApMemory));
  ApMemory m;
  memcpy(&m,q.data,sizeof m);
  assert(m.token && m.page>=AHM_FIRST && m.pages==pages && m.page+m.pages<=AHM_STOP);
  return m;
}
static L leaf(U n,U page) {
  L *pt=vmTable(space+n,page/512);
  return pt?pt[page%512]:0;
}
static B *backing(U n,U page) {
  return (B *)(leaf(n,page)&0x000ffffffffff000ULL);
}
static void check(void) {
  U tables=0,pages=0,live=0,metadata=0;
  for (U j=0;j<4;j++) {
    VmHeap *h=vmHeap(space+j);
    U reserved=0,present=0,maps=0;
    for (U k=1;k<512;k++) if (space[j].pd[k]) {
      assert(h && (space[j].pd[k]&(USER_PTE|PTE_WRITE|nxBit))==(USER_PTE|PTE_WRITE|nxBit));
      assert(vmUsed(h,k));
      ++maps;
    }
    if (!h) continue;
    ++metadata;
    assert(h->count && h->tables==maps);
    for (U k=0;k<h->count;k++) {
      VmRegion *r=h->map+k;
      ApMemory m=r->memory;
      reserved+=m.pages;
      present+=r->live;
      if (k) {
        ApMemory prev=h->map[k-1].memory;
        assert(prev.page+prev.pages<m.page);
      }
      assert(!leaf(j,m.page-1) && !leaf(j,m.page+m.pages));
      assert(!vmResolve(space+j,(L)m.page*4096-1,4));
      assert(!vmResolve(space+j,(L)(m.page+m.pages)*4096,6));
    }
    assert(reserved==h->pages && present==h->resident);
    assert(vmOwned(space+j)==present+1+maps);
    assert(run(j,AP_HEAP_INFO,0)==AP_OK && q.bytes==sizeof(ApHeapInfo));
    ApHeapInfo info;
    memcpy(&info,q.data,sizeof info);
    assert(info.version==AHM_VERSION && info.count==h->count && info.reserved==reserved);
    assert(info.resident==present && info.tables==maps && info.faults==h->faults);
    tables+=maps;pages+=reserved;live+=present;
  }
  assert(vmResident==live && vmPages==pages && frameHeld==pages-live);
  assert(frameFree+metadata+tables+live==initial);
}
static void exercise(U s,ApMemory m,U offset) {
  U page=m.page+offset;
  L rel=(L)page*4096;
  assert(!vmResolve(space+s,rel,7) && !vmResolve(space+s,rel,20));
  assert(vmResolve(space+s,rel+345,6) && !vmResolve(space+s,rel,4));
  assert((leaf(s,page)&(nxBit|7))==(nxBit|7));
  B *p=backing(s,page);
  for (U k=0;k<4096;k++) assert(!p[k]);
  memset(p,99,4096);
}
static void cleanup(void) {
  for (U i=0;i<4;i++) vmDestroy(space+i);
  check();
  assert(!frameHeld && !vmHeaps && !vmResident && !vmPages);
  for (U i=0;i<VM_UIDS;i++) assert(!vmByUid[i]);
  assert(initial==frameFree);
}
static void directed(void) {
  assert(run(0,AP_HEAP_ALLOC,0)==AP_BAD && run(0,AP_HEAP_ALLOC,~0u)==AP_BAD);
  assert(run(0,AP_HEAP_INFO,1)==AP_BAD);
  assert(run(0,AP_HEAP_FREE,0)==AP_STALE);
  for (failAt=1;failAt<=5;failAt++) {
    calls=0;
    assert(run(0,AP_HEAP_ALLOC,1800)==AP_FULL);
    cleanup();
  }
  failAt=0;
  ApMemory a=allocate(0,127);
  for (failAt=1;failAt<=3;failAt++) {
    calls=0;
    assert(run(0,AP_HEAP_ALLOC,1800)==AP_FULL);
    check();
    assert(vmPages==127 && vmHeap(space)->tables==1);
  }
  failAt=1;
  calls=0;
  assert(!vmResolve(space,(L)a.page*4096,4));
  check();
  failAt=0;
  ApMemory b=allocate(1,127);
  assert(a.page==b.page && a.token!=b.token);
  exercise(0,a,0);
  exercise(1,b,0);
  assert(backing(0,a.page)!=backing(1,b.page));
  assert(run(1,AP_HEAP_FREE,a.token)==AP_STALE);
  assert(vmCall(space,31,&q)==AP_DENIED);
  B *p=backing(0,a.page);
  assert(run(0,AP_HEAP_RESET,a.token)==AP_OK && !backing(0,a.page));
  for (U k=0;k<4096;k++) assert(!p[k]);
  exercise(0,a,0);
  assert(run(0,AP_HEAP_SEAL,a.token)==AP_OK && !(leaf(0,a.page)&2));
  assert(!vmResolve(space,(L)(a.page+1)*4096,6));
  assert(vmResolve(space,(L)(a.page+1)*4096,4) && !(leaf(0,a.page+1)&2));
  assert(run(0,AP_HEAP_RESET,a.token)==AP_DENIED);
  check();
  assert(run(0,AP_HEAP_FREE,a.token)==AP_OK && !vmResolve(space,(L)a.page*4096,4));
  assert(run(0,AP_HEAP_FREE,a.token)==AP_STALE);
  assert(backing(1,b.page)[0]==99);
  cleanup();
  for (U i=0;i<AHM_REGIONS;i++) allocate(0,1);
  assert(run(0,AP_HEAP_ALLOC,1)==AP_FULL);
  cleanup();
  a=allocate(0,AHM_MAX_PAGES);
  b=allocate(1,AHM_MAX_PAGES);
  assert(run(0,AP_HEAP_ALLOC,1)==AP_FULL && run(2,AP_HEAP_ALLOC,1)==AP_FULL);
  assert(!framesTake(frameFree-frameHeld+1,1,PAGE_LIMIT));
  ApMemory c=allocate(3,4096);
  exercise(0,a,a.pages-1);
  exercise(1,b,512);
  exercise(3,c,4095);
  check();
  U old=vmToken;
  vmToken=~0u;
  assert(run(3,AP_HEAP_ALLOC,1)==AP_FULL);
  vmToken=old;
  cleanup();
}
int main(void) {
  size_t bytes=384ULL<<20;
  B *ram=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);
  assert(ram!=MAP_FAILED);
  MemoryRange r={.type=7,.base=(L)ram,.pages=bytes>>12};
  assert(framesInit((const B *)&r,sizeof r,sizeof r));
  initial=frameTotal;
  directed();
  for (int j=0;j<30000;j++) {
    U n=rng()%4;
    VmHeap *h=vmHeap(space+n);
    if (!h || (h->count<100 && rng()%3==0)) {
      ApMemory m=allocate(n,1+rng()%96);
      exercise(n,m,rng()%m.pages);
    } else {
      VmRegion *v=h->map+rng()%h->count;
      ApMemory m=v->memory;
      switch (rng()%5) {
        case 0:
          assert(run(n,AP_HEAP_SEAL,m.token)==AP_OK);
          break;
        case 1:
          assert(run(n,AP_HEAP_RESET,m.token)==(v->sealed?AP_DENIED:AP_OK));
          break;
        case 2: {
          U offset=rng()%m.pages;
          if (!v->sealed && !leaf(n,m.page+offset)) exercise(n,m,offset);
          break;
        }
        default: assert(run(n,AP_HEAP_FREE,m.token)==AP_OK);
      }
    }
    if (!(j%31)) check();
  }
  cleanup();
  assert(!munmap(ram,bytes));
  printf("PASS AHM1 guards, private frames, commitments, UID limits, sealed pages, rollback and 30000 commands (%llu faults, %llu refusals)\n",vmFaults,vmDenials);
}
