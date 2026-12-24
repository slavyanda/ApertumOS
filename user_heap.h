#ifndef APERTUM_USER_HEAP
#define APERTUM_USER_HEAP
#include "native/heap_api.h"
// The first 2 MiB contain the fixed ABI. The rest of this PD is used for
// private, non-executable mappings. At least one guard page separates
// regions. The BSP manages all descriptors and PTEs between CPU tickets.
enum { VM_UIDS=32, VM_PER_UID=65536, VM_ALL=131072, VM_KEEP=16384 };
typedef struct {
  ApMemory memory;
  U sealed,live;
} VmRegion;
typedef struct VmHeap {
  struct VmHeap *next;
  UserSpace *owner;
  U uid,count,pages,resident,tables,faults;
  VmRegion map[AHM_REGIONS];
} VmHeap;
_Static_assert(sizeof(VmHeap)<=PAGE_BYTES && AHM_PAGE_SIZE==PAGE_BYTES,"AHM1 metadata page");
static VmHeap *vmHeaps;
static U vmByUid[VM_UIDS],vmPages,vmResident,vmToken;
static L vmFaults,vmDenials;

static VmHeap *vmHeap(UserSpace *s) {
  for (VmHeap *h=vmHeaps;h;h=h->next) if (h->owner==s) return h;
  return 0;
}
static U vmOwned(UserSpace *s) {
  VmHeap *h=vmHeap(s);
  return h?1+h->resident+h->tables:0;
}
static U vmCapacity(U uid,const VmHeap *h) {
  if (uid>=VM_UIDS || (h && (h->uid!=uid || h->count>=AHM_REGIONS)) ||
      vmToken==~0u || frameFree<=frameHeld+VM_KEEP) return 0;
  U n=frameFree-frameHeld-VM_KEEP;
  if (n>VM_ALL-vmPages) n=VM_ALL-vmPages;
  if (n>VM_PER_UID-vmByUid[uid]) n=VM_PER_UID-vmByUid[uid];
  U room=AHM_MAX_PAGES-(h?h->pages:0);
  return n>room?room:n;
}
static L *vmTable(UserSpace *s,U index) {
  return (L *)(s->pd[index]&0x000ffffffffff000ULL);
}
static int vmUsed(const VmHeap *h,U index) {
  U lo=index*512,hi=lo+512;
  for (U j=0;j<h->count;j++) {
    const ApMemory *m=&h->map[j].memory;
    if (m->page>=hi) break;
    if (lo<m->page+m->pages) return 1;
  }
  return 0;
}
static void vmPrune(VmHeap *h,U first,U last) {
  for (U k=first;k<=last;k++) {
    L *p=vmTable(h->owner,k);
    if (!p || vmUsed(h,k)) continue;
    h->owner->pd[k]=0;
    memset(p,0,PAGE_BYTES);
    dropPages(p);
    --h->tables;
  }
}
static void vmDelete(VmHeap *h) {
  VmHeap **link=&vmHeaps;
  while (*link && *link!=h) link=&(*link)->next;
  if (*link) *link=h->next;
  memset(h,0,PAGE_BYTES);
  dropPages(h);
}
static U vmAllocate(UserSpace *s,U uid,U n,ApMemory *out) {
  VmHeap *h=vmHeap(s);
  if (!s || !n || n>AHM_MAX_PAGES) return AP_BAD;
  if (uid>=VM_UIDS || (h && h->uid!=uid)) return AP_DENIED;
  if (n>vmCapacity(uid,h)) return AP_FULL;
  U start=AHM_FIRST,at=0;
  if (h) while (at<h->count) {
    ApMemory *m=&h->map[at].memory;
    if (start+n<m->page) break;
    start=m->page+m->pages+1;
    ++at;
  }
  if (start+n>AHM_STOP) return AP_FULL;
  U first=start/512,last=(start+n-1)/512,extra=!h;
  for (U k=first;k<=last;k++) extra+=!s->pd[k];
  if (frameFree-frameHeld-VM_KEEP<n+extra) return AP_FULL;
  if (!h) {
    h=newPages(1,1,PAGE_LIMIT);
    if (!h) return AP_FULL;
    h->uid=uid;
    h->owner=s;
    h->next=vmHeaps;
    vmHeaps=h;
  }
  // Acquire the page tables up front. Reserve one physical frame for
  // every future leaf. Other frame users cannot consume that commitment.
  for (U k=first;k<=last;k++) if (!s->pd[k]) {
    L *pt=newPages(1,1,PAGE_LIMIT);
    if (!pt) {
      vmPrune(h,first,last);
      if (!h->count) vmDelete(h);
      return AP_FULL;
    }
    s->pd[k]=(L)pt|USER_PTE|PTE_WRITE|nxBit;
    ++h->tables;
  }
  for (U j=h->count;j>at;j--) h->map[j]=h->map[j-1];
  *out=(ApMemory){++vmToken,start,n};
  h->map[at]=(VmRegion){.memory=*out};
  ++h->count;
  h->pages+=n;
  vmByUid[uid]+=n;
  vmPages+=n;
  frameHeld+=n;
  return AP_OK;
}
static int vmResolve(UserSpace *s,L relative,U bits) {
  if (relative>=((L)AHM_STOP<<12) || (bits!=4 && bits!=6)) return 0;
  U page=relative>>12;
  if (page<AHM_FIRST) return 0;
  VmHeap *h=vmHeap(s);
  if (!h) return 0;
  for (U j=0;j<h->count;j++) {
    VmRegion *r=h->map+j;
    if (page<r->memory.page) return 0;
    if (page>=r->memory.page+r->memory.pages) continue;
    if (r->sealed && bits==6) return 0;
    L *p=vmTable(s,page/512);
    if (!p || p[page%512] || !frameHeld) return 0;
    --frameHeld;
    B *data=newPages(1,1,PAGE_LIMIT);
    if (!data) { ++frameHeld;return 0; }
    p[page%512]=(L)data|USER_PTE|nxBit|(r->sealed?0:PTE_WRITE);
    ++r->live;
    ++h->resident;
    ++h->faults;
    ++vmResident;
    ++vmFaults;
    return 1;
  }
  return 0;
}
static void vmDiscard(VmHeap *h,VmRegion *r) {
  U unmap=r->live;
  for (U j=0;unmap && j<r->memory.pages;j++) {
    U page=r->memory.page+j;
    L *pt=vmTable(h->owner,page/512);
    B *p=(B *)(pt[page%512]&0x000ffffffffff000ULL);
    if (!p) continue;
    pt[page%512]=0;
    memset(p,0,PAGE_BYTES);
    dropPages(p);
    --unmap;
  }
  vmResident-=r->live;
  h->resident-=r->live;
  frameHeld+=r->live;
  r->live=0;
}
static void vmFree(VmHeap *h,U index) {
  ApMemory m=h->map[index].memory;
  vmDiscard(h,h->map+index);
  frameHeld-=m.pages;
  h->pages-=m.pages;
  vmPages-=m.pages;
  vmByUid[h->uid]-=m.pages;
  for (U j=index+1;j<h->count;j++) h->map[j-1]=h->map[j];
  h->map[--h->count]=(VmRegion){0};
  vmPrune(h,m.page/512,(m.page+m.pages-1)/512);
  if (!h->count) vmDelete(h);
}
static void vmDestroy(UserSpace *s) {
  VmHeap *h=vmHeap(s);
  if (!h) return;
  while (h->count>1) vmFree(h,h->count-1);
  vmFree(h,0);
}
static inline U vmCall(UserSpace *s,U uid,ApCall *q) {
  if (!s || uid>=VM_UIDS) return AP_DENIED;
  VmHeap *h=vmHeap(s);
  if (h && uid!=h->uid) return AP_DENIED;
  if (q->bytes || q->arg[1] || q->arg[2] || q->arg[3]) return AP_BAD;
  U a=q->arg[0];
  q->arg[0]=0;
  if (q->op==AP_HEAP_INFO) {
    if (a) return AP_BAD;
    ApHeapInfo *info=(ApHeapInfo *)q->data;
    *info=(ApHeapInfo){.version=AHM_VERSION,.limit=AHM_MAX_PAGES,.available=vmCapacity(uid,h)};
    if (h) {
      info->count=h->count;
      info->reserved=h->pages;
      info->resident=h->resident;
      info->tables=h->tables;
      info->faults=h->faults;
    }
    q->bytes=sizeof *info;
    return AP_OK;
  }
  if (q->op==AP_HEAP_ALLOC) {
    U result=vmAllocate(s,uid,a,(ApMemory *)q->data);
    if (result==AP_OK) q->bytes=sizeof(ApMemory);
    else if (result==AP_FULL) ++vmDenials;
    return result;
  }
  if (!h || !a) return AP_STALE;
  for (U j=0;j<h->count;j++) {
    VmRegion *r=h->map+j;
    if (a!=r->memory.token) continue;
    if (q->op==AP_HEAP_FREE) vmFree(h,j);
    else if (q->op==AP_HEAP_RESET) {
      if (r->sealed) return AP_DENIED;
      vmDiscard(h,r);
    } else if (q->op==AP_HEAP_SEAL) {
      if (r->sealed) return AP_OK;
      r->sealed=1;
      for (U k=0;k<r->memory.pages;k++) {
        U page=r->memory.page+k;
        vmTable(s,page/512)[page%512]&=~(L)PTE_WRITE;
      }
    } else return AP_BAD;
    return AP_OK;
  }
  return AP_STALE;
}
#endif
