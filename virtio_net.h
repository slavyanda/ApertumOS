#include "pci_bus.h"
// VirtIO 1.2 section 5.1. One receive/transmit pair, VERSION_1 header,
// coherent DMA into driver-owned buffers. No checksum or GSO offloading.
enum { VN_MAC=1<<5, VN_STATUS=1<<16, VN_HEADER=12, VN_RX=64, VN_TX=32, VN_BYTES=2048 };
typedef struct {
  ViPci bus;
  U dev,features;
  VirtQueue rx,tx;
  B input[VN_RX][VN_BYTES],output[VN_TX][VN_BYTES];
  int running,quarantined;
} Vnet;
static Vnet vn;

static int vnConfig(B *address) {
  volatile B *data=vn.bus.config;
  for (int j=0;j<16;j++) {
    B before=vn.bus.common->generation,any=0;
    for (U i=0;i<6;i++) any|=(address[i]=data[i]);
    if (vn.bus.common->generation==before) return any && !(address[0]&1);
  }
  return 0;
}
static int vnHealthy(void) {
  return vn.running && !vn.rx.broken && !vn.tx.broken &&
         vn.bus.common->status==VQ_READY;
}
static int vnLink(void) {
  return vnHealthy() && (!(vn.features&VN_STATUS) || (vn.bus.config[6]&1));
}
static void vnClose(void) {
  vn.running=0;
  if (!vn.bus.common) return;
  if (vpReset(&vn.bus)) {
    memset(vn.input,0,sizeof vn.input);
    memset(vn.output,0,sizeof vn.output);
  } else vn.quarantined=1;
}
static int vnOpen(U dev,B *address) {
  if (vn.quarantined || !(pciRead(dev+4)&2)) return 0;
  ViPci bus;
  if (!viDiscover(dev,&bus,8)) return 0;
  vn.bus=bus;
  diskBusMaster(dev);
  if (!vpBegin(&vn.bus,VN_MAC|VN_STATUS,VN_MAC,&vn.features) || !vnConfig(address) ||
      !vqInit(&vn.bus,&vn.rx,0,8,VN_RX) || !vqInit(&vn.bus,&vn.tx,1,8,VN_TX)) goto fail;
  for (U i=0;i<vn.rx.size;i++) {
    vn.rx.desc[i]=(ViDescriptor){(L)vn.input[i],VN_BYTES,VQ_WRITE,0};
    if (!vqPost(&vn.rx,i,VN_BYTES)) goto fail;
  }
  if (!vpReady(&vn.bus)) goto fail;
  vn.dev=dev;
  vn.running=1;
  vqKick(&vn.rx);
  return 1;
fail:
  vnClose();
  return 0;
}
static int vnInit(B *address) {
  for (U ordinal=0,dev;(dev=pciDevice(ordinal))!=0;ordinal++) {
    U id=pciRead(dev);
    if ((id==0x10411af4 || id==0x10001af4) && vnOpen(dev,address)) return 1;
  }
  return 0;
}
static int vnDrain(void) {
  ViUsed used;
  for (U j=0;j<vn.tx.size;j++) {
    int r=vqTake(&vn.tx,&used);
    if (r<=0) return r==0;
  }
  return 1;
}
static int vnSend(const B *data,U n) {
  if (!vnLink() || n<14 || n>1514 || !vnDrain()) return 0;
  for (U i=0;i<vn.tx.size;i++) {
    if (vn.tx.busy[i]) continue;
    B *b=vn.output[i];
    memset(b,0,VN_HEADER);
    memcpy(b+VN_HEADER,data,n);
    if (n<60) {
      memset(b+VN_HEADER+n,0,60-n);
      n=60;
    }
    vn.tx.desc[i]=(ViDescriptor){(L)b,VN_HEADER+n,0,0};
    if (!vqPost(&vn.tx,i,0)) return 0;
    vqKick(&vn.tx);
    return 1;
  }
  return 0;
}
static void vnPoll(void (*deliver)(B *,int)) {
  if (!vnHealthy() || !vnDrain()) return;
  U ids[VN_RX],n=0;
  while (n<vn.rx.size) {
    ViUsed item;
    int r=vqTake(&vn.rx,&item);
    if (r<0) return;
    if (!r) break;
    ids[n++]=item.id;
    B *b=vn.input[item.id];
    // No merging or segmentation negotiated. Never dispatch a frame with
    // missing checksum work, a GSO header or an out-of-range network MTU.
    if (item.length>=VN_HEADER+14 && item.length<=VN_HEADER+1514 && !b[0] && !b[1])
      deliver(b+VN_HEADER,(int)item.length-VN_HEADER);
  }
  // Withhold all completed heads until the poll has consumed the batch.
  for (U j=0;j<n;j++)
    if (!vqPost(&vn.rx,ids[j],VN_BYTES)) { vn.rx.broken=1; return; }
  if (n) vqKick(&vn.rx);
}
