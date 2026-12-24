#include "pci_bus.h"
// Intel 82801AA AC'97, PCM out at 48 kHz, stereo signed 16-bit. No IRQ.
static U mixer,busMaster;
static U bdl[32][2] __attribute__((aligned(16)));
static void sound16(U port,U v) {
  asm volatile("outw %%ax,%%dx"::"a"(v),"d"(port):"memory");
}
static void sound32(U port,U v) {
  asm volatile("outl %%eax,%%dx"::"a"(v),"d"(port):"memory");
}
static void acInit(L end) {
  if (end>0xffffffffULL || (L)(bdl+32)>0xffffffffULL) return;
  for (U ordinal=0,dev;(dev=pciDevice(ordinal))!=0;ordinal++) {
    if (pciRead(dev)!=0x24158086) continue;
    U a=pciRead(dev+16),b=pciRead(dev+20);
    if (!(a&1) || !(b&1) || a<5 || b<5 || a>0xff01 || b>0xffc1) continue;
    sound16(0xcfc,pciRead(dev+4)|5);
    mixer=a&~3u;
    busMaster=b&~3u;
    sound32(busMaster+44,2);
    sound16(mixer,0);
    sound16(mixer+2,0);
    sound16(mixer+24,0x0808);
    return;
  }
}
static int acStop(void) {
  if (!busMaster) return 1;
  out(busMaster+27,0);
  out(busMaster+27,2);
  for (U j=0;j<10000;j++) if (!(in(busMaster+27)&2)) return 1;
  return 0;
}
static int acPlayback(short (*data)[2],U frames) {
  if (!frames || frames>32*16384 || !acStop() || !busMaster) return 0;
  U descriptors=0;
  while (frames) {
    U n=frames>16384?16384:frames;
    bdl[descriptors][0]=(U)(L)data;
    bdl[descriptors++][1]=2*n;
    frames-=n;
    data+=n;
  }
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  sound32(busMaster+16,(U)(L)bdl);
  out(busMaster+22,28);
  out(busMaster+21,descriptors-1);
  out(busMaster+27,1);
  return 1;
}
