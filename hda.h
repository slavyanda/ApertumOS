#include "pci_bus.h"
// Intel High Definition Audio. Poll CORB/RIRB, use one output stream,
// no interrupts or input DMA. All device-visible objects are permanent.
typedef unsigned short Hd16;
typedef struct { L address; U length,flags; } HdBuffer;
_Static_assert(sizeof(HdBuffer)==16,"HDA buffer descriptor");
typedef struct {
  volatile B *reg;
  U cmdMask,replyMask,wp,rp,stream,error,commands,timeouts;
  U bytes,lastPosition;
  int running,ready;
} HdController;
static HdController hda;
static volatile U hdCommands[256] __attribute__((aligned(128)));
static volatile U hdReplies[256][2] __attribute__((aligned(128)));
static HdBuffer hdList[65] __attribute__((aligned(128)));
static B hdSilence[32768] __attribute__((aligned(128)));
#define HD8(r) (*(volatile B *)(hda.reg+(r)))
#define HD16(r) (*(volatile Hd16 *)(hda.reg+(r)))
#define HD32(r) (*(volatile U *)(hda.reg+(r)))
static int hdWait(U reg,U mask,U value) {
  L start=ticks;
  for (U j=0;j<8000000 && ticks-start<12;j++) {
    if ((HD8(reg)&mask)==value) return 1;
    asm volatile("pause");
  }
  return 0;
}
static void hdSetAddress(U r,L addr) {
  HD32(r+4)=(U)(addr>>32);
  HD32(r)=(U)addr;
}
static int hdaVerb(U cad,U nid,U cmd,U *reply) {
  if (cad>=15 || nid>127 || cmd>=0x100000 || hda.timeouts || hda.commands>=4096) return 0;
  hda.commands++;
  hda.wp=(hda.wp+1)&hda.cmdMask;
  hdCommands[hda.wp]=(cad<<28)|(nid<<20)|cmd;
  __atomic_thread_fence(__ATOMIC_RELEASE);
  HD16(0x48)=hda.wp;
  L start=ticks;
  for (U j=0;j<8000000 && ticks-start<12;j++) {
    if ((HD8(0x5d)&4) || (HD8(0x4d)&1)) break;
    U pos=HD16(0x58)&hda.replyMask;
    if (pos!=hda.rp) {
      __atomic_thread_fence(__ATOMIC_ACQUIRE);
      hda.rp=(hda.rp+1)&hda.replyMask;
      U value=hdReplies[hda.rp][0],extra=hdReplies[hda.rp][1];
      HD8(0x5d)=1;
      if (extra&16) continue;
      if ((extra&15)!=cad) break;
      *reply=value;
      return 1;
    }
    asm volatile("pause");
  }
  hda.timeouts++;
  return 0;
}
#include "hda_codec.h"
static HdCodec codec;
static U hdRingSize(U r) {
  U cap=HD8(r);
  U size=(cap&64)?2:(cap&32)?1:0;
  if (!(cap&(16u<<size))) return 0;
  HD8(r)=(B)((cap&240)|size);
  if ((HD8(r)&3)!=size) return 0;
  return size==2?255:size==1?15:1;
}
static int hdStop(void) {
  if (!hda.running) return 1;
  U s=hda.stream;
  HD8(s)&=~2;
  if (!hdWait(s,2,0)) {
    hda.error=12;
    hda.ready=0;
    return 0;
  }
  hda.lastPosition=HD32(s+4);
  HD8(s+3)=28;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  hda.running=0;
  return 1;
}
static int hdPlayback(short (*data)[2],U frames) {
  if (!frames || frames>WAVE_MAX_FRAMES || !hda.ready || !hdStop()) return 0;
  U s=hda.stream;
  HD8(s)=1;
  if (!hdWait(s,1,1)) { hda.error=10;return 0; }
  HD8(s)=0;
  if (!hdWait(s,1,0)) { hda.error=11;return 0; }
  HD8(s+3)=28;
  HD8(s+2)=HD_TAG<<4;
  U bytes=(frames*4+127)&~127u;
  hda.bytes=bytes;
  hda.lastPosition=0;
  // The hardware is cyclic. A single completed data descriptor is followed
  // by a silent interval long enough for the event loop to stop the DMA.
  hdList[0]=(HdBuffer){(L)data,bytes,1};
  for (U j=1;j<=64;j++) hdList[j]=(HdBuffer){(L)hdSilence,sizeof hdSilence,0};
  HD32(s+8)=bytes+64*sizeof hdSilence;
  HD16(s+12)=64;
  HD16(s+18)=HD_FORMAT;
  hdSetAddress(s+24,(L)hdList);
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  hda.error=0;
  hda.running=1;
  HD8(s)=2;
  if (!hdWait(s,2,2)) { hda.error=13;hdStop();return 0; }
  return 1;
}
static int hdFinished(void) {
  if (!hda.running) return 1;
  U status=HD8(hda.stream+3);
  if (status&24) hda.error=14;
  hda.lastPosition=HD32(hda.stream+4);
  return (status&28) || hda.lastPosition>=hda.bytes;
}
static int hdOpen(U dev,L bar,L bufferEnd) {
  if (!bar || (bar&0x3fff) || !mapDevice(bar,16384)) return 0;
  hda=(HdController){.reg=(volatile B *)bar,.error=1};
  U cap=HD16(0),inputs=(cap>>8)&15,outputs=(cap>>12)&15;
  if (!outputs || inputs+outputs>30 || HD8(3)!=1) return 0;
  if (!(cap&1) && ((bufferEnd|(L)(hdCommands+256)|(L)(hdReplies+256)|
                   (L)(hdList+65)|(L)(hdSilence+sizeof hdSilence))>>32)) return 0;
  hda.stream=0x80+32*inputs;
  diskBusMaster(dev);
  HD32(0x20)=0;
  HD8(0x4c)=HD8(0x5c)=0;
  hda.error=2;
  if (!hdWait(0x4c,2,0) || !hdWait(0x5c,2,0)) return 0;
  HD32(8)=0;
  if (!hdWait(8,1,0)) return 0;
  // Two PIT edges guarantee at least 10 ms after each reset transition.
  L start=ticks;
  for (U j=0;j<8000000 && ticks-start<2;j++) asm volatile("pause");
  HD32(8)=1;
  if (!hdWait(8,1,1)) return 0;
  start=ticks;
  for (U j=0;j<8000000 && ticks-start<2;j++) asm volatile("pause");
  hda.error=3;
  U present=HD16(14)&0x7fff;
  if (!present) return 0;
  HD16(14)=present;
  hda.error=4;
  hda.cmdMask=hdRingSize(0x4e);
  hda.replyMask=hdRingSize(0x5e);
  if (!hda.cmdMask || !hda.replyMask) return 0;
  hdSetAddress(0x40,(L)hdCommands);
  hdSetAddress(0x50,(L)hdReplies);
  HD16(0x48)=0;
  HD16(0x4a)=0x8000;
  HD16(0x4a)=0;
  HD16(0x58)=0x8000;
  if ((HD16(0x4a)&0x80ff) || (HD16(0x58)&255)) return 0;
  HD16(0x5a)=1;
  HD8(0x4d)=1;
  HD8(0x5d)=5;
  HD8(0x5c)=3;
  HD8(0x4c)=2;
  hda.error=5;
  if (hdWait(0x5c,2,2) && hdWait(0x4c,2,2)) {
    hda.error=6;
    for (U i=0;i<15 && !hda.timeouts;i++)
      if ((present&(1u<<i)) && hdProbe(&codec,i)) { hda.ready=1;break; }
    if (hda.timeouts) hda.error=7;
  }
  // All required verbs were acknowledged. No unsolicited messages needed.
  HD8(0x4c)=HD8(0x5c)=0;
  if (!hdWait(0x4c,2,0) || !hdWait(0x5c,2,0)) {
    hda.ready=0;
    hda.error=8;
  }
  if (hda.ready) hda.error=0;
  return hda.ready;
}
static void hdInit(L bufferEnd) {
  for (U i=0,dev;(dev=pciDevice(i))!=0;i++) {
    if (pciRead(dev+8)>>16!=0x0403 || !(pciRead(dev+4)&2)) continue;
    U low=pciRead(dev+16);
    if (low&3) continue;
    L addr=low&~15u;
    if (low&4) addr|=(L)pciRead(dev+20)<<32;
    if (hdOpen(dev,addr,bufferEnd) || hda.error==8) break;
  }
}
#undef HD8
#undef HD16
#undef HD32
