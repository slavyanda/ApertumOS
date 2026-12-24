#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
static volatile L ticks;
static U pciRead(U addr) { (void)addr;return ~0u; }
static void diskBusMaster(U dev) { (void)dev; assert(0); }
#include "virtio_pci.h"
#include "virtqueue.h"
#include "virtio_net.h"

static U delivered;
static void deliver(B *frame,int n) {
  assert(n==1514 && frame[0]==0xa1 && frame[1513]==0x79);
  delivered++;
}
static void complete(VirtQueue *q,U id,U bytes) {
  q->device.entries[q->device.index&(q->size-1)]=(ViUsed){id,bytes};
  q->device.index++;
}
int main(void) {
  B address[6]={0},config[8]={0};
  assert(!vnInit(address));
  ViCommon c={.deviceFeatures=VN_MAC|VN_STATUS|1,.queues=2,.size=64};
  Vi16 bells[2]={123,123};
  vn.bus=(ViPci){.common=&c,.config=config,.notify=bells,.notifyBytes=4,.multiplier=2};
  assert(vpBegin(&vn.bus,VN_MAC|VN_STATUS,VN_MAC,&vn.features));
  assert(!vnConfig(address));
  config[0]=1;
  assert(!vnConfig(address));
  config[0]=2;
  config[5]=12;
  assert(vnConfig(address) && !memcmp(address,config,6));
  assert(vqInit(&vn.bus,&vn.rx,0,8,VN_RX));
  c.enable=0;
  c.offset=1;
  assert(vqInit(&vn.bus,&vn.tx,1,8,VN_TX) && vpReady(&vn.bus));
  vn.running=1;
  assert(vnHealthy() && !vnLink());
  config[6]=1;
  assert(vnLink());
  for (U j=0;j<VN_RX;j++) assert(vqPost(&vn.rx,j,VN_BYTES));
  for (U step=0;step<65540;step++) {
    U id=step%VN_RX;
    B *b=vn.input[id];
    b[VN_HEADER]=0xa1;
    b[VN_HEADER+1513]=0x79;
    complete(&vn.rx,id,VN_HEADER+1514);
    vnPoll(deliver);
    assert(vn.rx.pending==VN_RX && vn.rx.busy[id]);
  }
  assert(delivered==65540 && !bells[0] && vn.rx.next==4);
  complete(&vn.rx,0,8); // undersized
  complete(&vn.rx,1,VN_HEADER+1515);
  vn.input[2][1]=1; // GSO not negotiated
  complete(&vn.rx,2,VN_HEADER+1514);
  vn.input[3][0]=1; // checksum work not negotiated
  complete(&vn.rx,3,VN_HEADER+1514);
  vnPoll(deliver);
  assert(delivered==65540 && vnHealthy());
  B packet[1514]={42};
  assert(!vnSend(packet,13) && !vnSend(packet,1515));
  for (U i=0;i<VN_TX;i++) assert(vnSend(packet,i?1514:14));
  assert(bells[1]==1 && !vnSend(packet,14) && vn.tx.pending==VN_TX);
  assert(vn.tx.desc[0].len==VN_HEADER+60 && vn.tx.desc[1].len==VN_HEADER+1514);
  assert(!vn.output[0][VN_HEADER+59] && vn.output[0][VN_HEADER]==42);
  for (U i=0;i<VN_TX;i++) complete(&vn.tx,VN_TX-1-i,0);
  assert(vnDrain() && !vn.tx.pending);
  assert(vnSend(packet,14));
  complete(&vn.tx,0,0);
  assert(vqWait(&vn.tx,0));
  complete(&vn.rx,4,VN_HEADER+1514);
  complete(&vn.rx,4,VN_HEADER+1514);
  vnPoll(deliver);
  assert(vn.rx.broken && !vnHealthy() && !vnSend(packet,14));
  vnClose();
  assert(!vn.running && !vn.quarantined && !c.status);
  for (U i=0;i<VN_RX;i++) assert(!vn.input[i][VN_HEADER]);
  puts("PASS VirtIO Net, 65540 RX, MTU, TX saturation, MAC, link, reset and duplicate head");
}
