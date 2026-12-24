// Memory-only transport model. Exercise the PCI capability parser, queue
// visibility, index rollover and failure handling without access to ports.
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
static volatile L ticks;
static U config[64];
static U pciRead(U addr) {
  assert(!(addr&3) && addr<256);
  return config[addr/4];
}
#include "virtio_pci.h"
#include "virtqueue.h"

static void cap(U where,U type,U offset,U size,U next) {
  U *p=config+where/4;
  p[0]=9|(next<<8)|((type==2?20:16)<<16)|(type<<24);
  p[1]=0;
  p[2]=offset;
  p[3]=size;
  if (type==2) p[4]=4;
}
static void pci(void) {
  ViPci bus;
  U limits[]={8,16,24,136};
  assert(!viDiscover(0,&bus,8));
  config[4]=0x10000004;
  config[5]=1;
  config[0x34/4]=0x40;
  cap(0x40,1,0,56,0x50);
  cap(0x50,2,256,512,0x64);
  for (int i=0;i<4;i++) {
    cap(0x64,4,0x400,limits[i],0);
    assert(viDiscover(0,&bus,limits[i]));
    assert((L)bus.common==0x110000000ULL && (L)bus.config==0x110000400ULL);
    assert((L)bus.notify==0x110000100ULL && bus.notifyBytes==512 && bus.multiplier==4);
    assert(!viDiscover(0,&bus,limits[i]+1));
  }
  cap(0x64,4,0x400,24,0x50);
  assert(!viDiscover(0,&bus,8)); // linked list cycle
  cap(0x64,4,0x400,24,0x74);
  cap(0x74,1,0,56,0);
  assert(!viDiscover(0,&bus,8)); // duplicate common config
  cap(0x64,4,0x400,24,0);
  config[0x54/4]=6;
  assert(!viDiscover(0,&bus,8));
  config[0x54/4]=0;
  config[0x58/4]=3;
  assert(!viDiscover(0,&bus,8));
  config[0x58/4]=256;
  config[4]|=1;
  assert(!viDiscover(0,&bus,8));
}
static void complete(VirtQueue *q,U id,U len) {
  Vi16 i=q->device.index;
  q->device.entries[i&(q->size-1)]=(ViUsed){id,len};
  q->device.index++;
}
int main(void) {
  pci();
  ViCommon c={.deviceFeatures=545,.queues=2,.size=256,.offset=3};
  Vi16 bells[64]={0};
  ViPci bus={.common=&c,.notify=bells,.notifyBytes=sizeof bells,.multiplier=4};
  static VirtQueue q;
  U enabled;
  assert(!vpBegin(&bus,4,4,&enabled) && (c.status&VQ_FAILED));
  c.deviceFeatures=32;
  assert(!vpBegin(&bus,32,32,&enabled));
  c.deviceFeatures=545;
  assert(vpBegin(&bus,544,512,&enabled) && enabled==544);
  assert(!vqInit(&bus,&q,2,1,128) && !vqInit(&bus,&q,0,9,8));
  bus.notifyBytes=13;
  assert(!vqInit(&bus,&q,1,8,64));
  bus.notifyBytes=14;
  assert(vqInit(&bus,&q,1,8,64) && q.size==64 && c.enable && q.driver.flags==1);
  assert(!vqInit(&bus,&q,1,8,64));
  assert(vpReady(&bus));
  q.next=q.driver.index=q.device.index=65534;
  for (U j=0;j<64;j++) assert(vqPost(&q,j,16));
  assert(!vqPost(&q,0,0) && !vqPost(&q,64,0) && q.driver.index==62);
  vqKick(&q);
  assert(bells[6]==1);
  ViUsed r;
  assert(!vqTake(&q,&r));
  for (U j=0;j<64;j++) complete(&q,63-j,16);
  for (U j=0;j<64;j++) assert(vqTake(&q,&r)==1 && r.id==63-j && r.length==16);
  assert(!vqTake(&q,&r) && !q.pending && q.next==62);
  assert(vqPost(&q,0,20));
  complete(&q,0,20);
  assert(vqWait(&q,20));
  for (U kind=0;kind<6;kind++) {
    c.enable=0;
    c.status=11;
    assert(vqInit(&bus,&q,1,2,8) && vpReady(&bus));
    assert(vqPost(&q,0,8));
    if (kind==0) complete(&q,9,0);
    if (kind==1) complete(&q,1,8);
    if (kind==2) complete(&q,0,9);
    if (kind==3) { complete(&q,0,8); complete(&q,0,8); }
    if (kind==4) c.status|=64;
    if (kind==5) { complete(&q,0,7); assert(!vqWait(&q,8)); }
    assert(vqTake(&q,&r)<0 && q.broken && !vqPost(&q,0,0));
    assert(vpReset(&bus));
  }
  puts("PASS VirtIO PCI, feature rejection, used lengths, lost/duplicate heads, bounds and wrap");
}
