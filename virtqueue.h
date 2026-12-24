// Fixed split virtqueues. The device sees only the descriptor, available
// and used areas. Software records outstanding heads and used byte bounds
// separately. One CPU owns a queue at a time, even on SMP.
enum { VQ_COUNT=128, VQ_NEXT=1, VQ_WRITE=2, VQ_READY=15, VQ_FAILED=128 };
typedef struct {
  Vi16 flags, index, slots[VQ_COUNT];
} VqDriver;
typedef struct {
  Vi16 flags, index;
  ViUsed entries[VQ_COUNT];
} VqDevice;
typedef struct __attribute__((aligned(64))) {
  volatile ViDescriptor desc[VQ_COUNT];
  volatile VqDriver driver;
  volatile VqDevice device;
  volatile Vi16 *doorbell;
  volatile ViCommon *common;
  Vi16 size,number,next,pending;
  U limit[VQ_COUNT];
  B busy[VQ_COUNT];
  int broken;
} VirtQueue;
_Static_assert(__builtin_offsetof(VirtQueue,device)%4==0 && sizeof(VqDriver)==260,
               "VirtIO split ring alignment");

static int vpReset(ViPci *bus) {
  volatile ViCommon *c=bus->common;
  if (!c) return 0;
  c->status=0;
  for (U j=0;j<1000000;j++) {
    if (!c->status) {
      __atomic_thread_fence(__ATOMIC_SEQ_CST);
      return 1;
    }
    asm volatile("pause");
  }
  return 0;
}
// Accept only explicitly supported device features plus VERSION_1.
// Event indices, packed queues, indirect buffers and all offloads stay off.
static int vpBegin(ViPci *bus,U supported,U required,U *enabled) {
  if (!vpReset(bus)) return 0;
  volatile ViCommon *c=bus->common;
  c->status=1;
  c->status=3;
  c->deviceSelect=1;
  if (!(c->deviceFeatures&1)) goto fail;
  c->deviceSelect=0;
  U lo=c->deviceFeatures & supported;
  if ((lo&required)!=required) goto fail;
  c->driverSelect=0;
  c->driverFeatures=lo;
  c->driverSelect=1;
  c->driverFeatures=1;
  c->status=11;
  if (c->status!=11 || !c->queues) goto fail;
  *enabled=lo;
  return 1;
fail:
  c->status|=VQ_FAILED;
  return 0;
}
static int vpReady(ViPci *bus) {
  if (bus->common->status!=11) return 0;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  bus->common->status=VQ_READY;
  return bus->common->status==VQ_READY;
}
static int vqInit(ViPci *bus,VirtQueue *q,U number,U minimum,U maximum) {
  volatile ViCommon *c=bus->common;
  if (!c || !bus->notify || c->status!=11 || number>=c->queues ||
      !minimum || minimum>maximum || maximum>VQ_COUNT) return 0;
  c->select=number;
  if (c->enable || c->size<minimum) return 0;
  U size=1;
  for (;2*size<=c->size && 2*size<=maximum;size*=2) {}
  if (size<minimum) return 0;
  c->size=size;
  if (c->size!=size) return 0;
  L offset=(L)c->offset*bus->multiplier;
  if ((offset&1) || offset+2>bus->notifyBytes) return 0;
  memset(q,0,sizeof *q);
  q->common=c;
  q->size=size;
  q->number=number;
  q->driver.flags=1; // NO_INTERRUPT
  q->doorbell=bus->notify+offset/2;
  viAddress(c->desc,q->desc);
  viAddress(c->driver,&q->driver);
  viAddress(c->device,&q->device);
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  c->enable=1;
  return c->enable==1;
}
static void vqKick(VirtQueue *q) {
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  *q->doorbell=q->number;
}
// A device-owned descriptor chain is immutable until its head comes back.
// Writable is the sum of all device-writable bytes in the chain.
static int vqPost(VirtQueue *q,U head,U writable) {
  if (q->broken || head>=q->size || q->busy[head] || q->pending>=q->size) return 0;
  q->busy[head]=1;
  q->limit[head]=writable;
  q->pending++;
  Vi16 next=q->driver.index;
  q->driver.slots[next&(q->size-1)]=head;
  __atomic_thread_fence(__ATOMIC_RELEASE);
  q->driver.index=next+1;
  return 1;
}
// Returns a completed head (1), empty (0) or an invalid completion (-1).
static int vqTake(VirtQueue *q,ViUsed *result) {
  if (q->broken || q->common->status!=VQ_READY) goto failed;
  Vi16 count=q->device.index-q->next;
  if (!count) return 0;
  if (count>q->pending) goto failed;
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  ViUsed item=q->device.entries[q->next&(q->size-1)];
  if (item.id>=q->size || !q->busy[item.id] || item.length>q->limit[item.id])
    goto failed;
  q->next++;
  q->pending--;
  q->busy[item.id]=0;
  *result=item;
  return 1;
failed:
  q->broken=1;
  return -1;
}
static int vqWait(VirtQueue *q,U minimum) {
  L start=ticks;
  for (U i=0;i<40000000 && ticks-start<500;i++) {
    ViUsed item;
    int state=vqTake(q,&item);
    if (state<0) return 0;
    if (state>0) {
      if (!item.id && item.length>=minimum) return 1;
      break;
    }
    asm volatile("pause");
  }
  q->broken=1;
  return 0;
}
