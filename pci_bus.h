#ifndef APERTUM_PCI_BUS_H
#define APERTUM_PCI_BUS_H
// Mechanism 1, segment 0. Follow only bridges already numbered by firmware.
// No writes to configuration space or BAR sizing probes during enumeration.
// A bus is enqueued at most once. The BDF table fits the entire segment.
static U pciFunctions[256*32*8],pciFunctionCount,pciBusCount,pciRejected;
static void pciInventory(void) {
  B order[256]={0},last[256]={255};
  pciFunctionCount=pciRejected=0;
  pciBusCount=1;
  for (U j=0;j<pciBusCount;j++) {
    U bus=order[j];
    for (U slot=0;slot<32;slot++) {
      U first=0x80000000u|(bus<<16)|(slot<<11);
      U functions=1;
      for (U fn=0;fn<functions;fn++) {
        U dev=first|(fn<<8),vendor=pciRead(dev)&65535;
        if (!vendor || vendor==65535) continue;
        U header=pciRead(dev+12)>>16;
        if (!fn && (header&128)) functions=8;
        pciFunctions[pciFunctionCount++]=dev;
        if ((header&127)!=1 || pciRead(dev+8)>>16!=0x0604) continue;
        U numbers=pciRead(dev+24);
        U secondary=(numbers>>8)&255,subordinate=(numbers>>16)&255;
        if ((numbers&255)!=bus || secondary<=bus || secondary>subordinate ||
            subordinate>last[bus] || last[secondary] || pciBusCount>=256) {
          pciRejected++;
          continue;
        }
        last[secondary]=subordinate;
        order[pciBusCount++]=secondary;
      }
    }
  }
}
static U pciDevice(U index) {
  if (!pciBusCount) pciInventory();
  return index<pciFunctionCount?pciFunctions[index]:0;
}
#endif
