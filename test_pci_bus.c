#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
static U reads;
static U config[65536][7];
static U pciRead(U reg) {
  assert((reg&0xff000003)==0x80000000 && (reg&255)<=24);
  reads++;
  return config[(reg>>8)&65535][(reg&255)>>2];
}
#include "pci_bus.h"
static U add(U bus,U slot,U function,U header) {
  U index=bus*256+slot*8+function;
  config[index][0]=0x12345678;
  config[index][3]=header<<16;
  return 0x80000000|(index<<8);
}
static U bridge(U bus,U slot,U primary,U secondary,U last) {
  U dev=add(bus,slot,0,1);
  U *p=config[(dev>>8)&65535];
  p[2]=0x06040000;
  p[6]=primary|(secondary<<8)|(last<<16);
  return dev;
}
int main(void) {
  assert(!pciDevice(0) && !pciFunctionCount && pciBusCount==1 && reads==32);
  U multi=add(0,0,0,128);
  U other=add(0,0,7,0);
  add(0,2,1,0); // unreachable, function zero missing
  U first=bridge(0,3,0,4,12);
  bridge(0,4,0,4,12); // duplicate
  bridge(0,5,0,15,14); // inverted range
  bridge(0,6,9,16,16); // wrong primary
  U high=bridge(0,8,0,255,255);
  U second=bridge(4,1,4,7,8);
  bridge(4,2,4,4,5); // cycle
  bridge(4,3,4,9,13); // outside its parent's range
  U drive=add(7,31,0,0);
  U last=add(255,31,0,0);
  add(12,1,0,0); // no path
  pciInventory();
  assert(pciRejected==5 && pciBusCount==4 && pciFunctionCount==12);
  assert(pciDevice(0)==multi && pciDevice(1)==other && pciDevice(2)==first);
  assert(pciDevice(6)==high && pciDevice(7)==second && pciDevice(10)==last);
  assert(pciDevice(11)==drive && !pciDevice(12));
  U count=reads;
  for (U j=0;j<1000;j++) assert(pciDevice(j%12));
  assert(reads==count);
  // Fill the entire segment, including bus 255, slot 31, function 7.
  memset(config,0,sizeof config);
  for (U i=0;i<65536;i++) add(i>>8,(i>>3)&31,i&7,128);
  for (U i=0;i<255;i++) {
    bridge(i,0,i,i+1,255);
    config[i*256][3]|=128<<16;
  }
  pciInventory();
  assert(pciBusCount==256 && !pciRejected && pciFunctionCount==65536);
  assert(pciDevice(65535)==0x80ffff00 && !pciDevice(65536));
  puts("PASS PCI enumeration, nested bridges, invalid paths, cache and 65536 functions");
}
