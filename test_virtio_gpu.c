#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
static volatile L ticks;
static U pciRead(U addr) { (void)addr;return ~0u; }
static void diskBusMaster(U dev) { (void)dev; assert(0); }
enum { PAGE_LIMIT=1024, W=1280,H=800 };
static const L surfaceBytes=W*H*4;
static int vgStaged,displayValid;
static U *video,pitch,swapRGB;
typedef struct { int left,top,right,bottom; } Damage;
static void *newPages(L count,L align,L limit) {
  (void)count; (void)align; (void)limit; assert(0); return 0;
}
#include "virtio_pci.h"
#include "virtqueue.h"
static void complete(VirtQueue *q);
#define vqKick complete
#include "virtio_gpu.h"
#undef vqKick

static U surface[W*H],old[W*H];
static U logTypes[64],count;
static VgRect transferred;
enum { NORMAL,NO_DISPLAY,BAD_TYPE,OLD_FENCE,NO_FENCE,SHORT_READ,TOO_LONG };
static U fault;
static void complete(VirtQueue *q) {
  vqKick(q);
  assert(q==&vg.control && q->busy[0] && q->pending==1);
  assert(q->desc[0].addr==(L)&vg.command && q->desc[0].next==1 && q->desc[0].flags==VQ_NEXT);
  assert(q->desc[1].addr==(L)&vg.reply && q->desc[1].flags==VQ_WRITE);
  VgCommand *c=&vg.command;
  VgReply *reply=&vg.reply;
  U type=c->header.type,n=q->desc[0].len;
  assert(c->header.fence==vg.fence && c->header.flags==VG_FENCE);
  assert(count<64);
  logTypes[count++]=type;
  reply->header=c->header;
  reply->header.type=type==VG_INFO?VG_DISPLAYS:VG_OK;
  assert(q->desc[1].len==(type==VG_INFO?408:24));
  switch (type) {
    case VG_INFO:
      assert(n==24);
      if (fault!=NO_DISPLAY) reply->displays[5].enabled=1;
      break;
    case VG_CREATE:
      assert(n==40 && c->u.create.id==1 && c->u.create.format==2);
      assert(c->u.create.w==W && c->u.create.h==H);
      break;
    case VG_ATTACH:
      assert(n==48 && c->u.attach.id==1 && c->u.attach.count==1);
      assert(c->u.attach.start==(L)surface && c->u.attach.bytes==sizeof surface);
      break;
    case VG_SCANOUT:
      assert(n==48 && c->u.scanout.id==1 && c->u.scanout.screen==5);
      assert(c->u.scanout.rect.w==W && c->u.scanout.rect.h==H);
      break;
    case VG_TRANSFER:
      transferred=c->u.transfer.rect;
      assert(n==56 && c->u.transfer.id==1 && transferred.w && transferred.h);
      assert(transferred.x+transferred.w<=W && transferred.y+transferred.h<=H);
      assert(c->u.transfer.offset==4*(transferred.y*W+transferred.x));
      break;
    case VG_FLUSH:
      assert(n==48 && c->u.flush.id==1);
      assert(!memcmp(&c->u.flush.rect,&transferred,sizeof transferred));
      break;
    default:assert(0);
  }
  U bytes=q->desc[1].len;
  if (fault==BAD_TYPE) reply->header.type=0x1200;
  if (fault==OLD_FENCE) reply->header.fence--;
  if (fault==NO_FENCE) reply->header.flags=0;
  if (fault==SHORT_READ) bytes--;
  if (fault==TOO_LONG) bytes++;
  q->device.entries[q->device.index&(q->size-1)]=(ViUsed){0,bytes};
  q->device.index++;
}
int main(void) {
  vgInit();
  assert(!vg.active && !vg.failed);
  ViCommon c={.deviceFeatures=1,.queues=2,.size=64};
  Vi16 bell=255;
  vg.bus=(ViPci){.common=&c,.notify=&bell,.notifyBytes=2};
  U features=9;
  for (fault=NO_DISPLAY;fault<=TOO_LONG;fault++) {
    c.enable=0;
    assert(vpBegin(&vg.bus,0,0,&features) && !features);
    assert(vqInit(&vg.bus,&vg.control,0,4,16) && vpReady(&vg.bus));
    assert(!vgCreate());
  }
  fault=NORMAL;
  count=0;
  c.enable=0;
  assert(vpBegin(&vg.bus,0,0,&features) && vqInit(&vg.bus,&vg.control,0,4,16));
  assert(vpReady(&vg.bus));
  vg.surface=video=surface;
  vg.saved=old;
  vg.oldPitch=1408;
  vg.oldSwap=1;
  vg.active=1;
  vg.dirty=(Damage){0,0,W,H};
  assert(vgCreate());
  vgPresent();
  assert(!bell && count==6 && !memcmp(logTypes,(U[]){VG_INFO,VG_CREATE,VG_ATTACH,
         VG_SCANOUT,VG_TRANSFER,VG_FLUSH},6*sizeof(U)));
  vgDamage(-20,-20,0,8);
  vgPresent();
  assert(count==6);
  vgDamage(120,51,162,100);
  vgDamage(101,65,W+13,H+21);
  vgPresent();
  assert(count==8 && transferred.x==101 && transferred.y==51 && transferred.w==W-101 &&
         transferred.h==H-51);
  fault=OLD_FENCE;
  displayValid=1;
  vgDamage(0,0,1,1);
  vgPresent();
  assert(!c.status && !displayValid && !vg.active && vg.failed);
  assert(video==old && pitch==1408 && swapRGB);
  vgPresent();
  assert(count==9);
  puts("PASS VirtIO GPU display selection, resource, offset, clipping, fences and reset");
}
