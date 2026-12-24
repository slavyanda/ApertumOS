#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "wave.h"

static U variant,selected,amp,gain,tag,pin;
static int hdaVerb(U cad,U nid,U cmd,U *reply) {
  assert(cad==3 && nid<128);
  *reply=0;
  if (nid==0) {
    if (cmd==0xf0000) *reply=0x1234;
    else if (cmd==0xf0004) *reply=variant==1?0x7f0002:0x10001;
    else assert(0);
    return 1;
  }
  if (nid==1) {
    switch (cmd) {
      case 0xf0005:*reply=variant==2?2:1;break;
      case 0xf0004:*reply=0x20006;break;
      case 0xf000a:*reply=variant==3?0x40:0x20040;break;
      case 0xf000b:*reply=1;break;
      case 0xf000d:*reply=0x80002020;break;
      case 0xf0012:*reply=0x2000;break;
      case 0x70500:break;
      default:assert(0);
    }
    return 1;
  }
  assert(nid<8);
  switch (cmd) {
    case 0xf0009:{
      // DAC, mixer (cycle in link 0), selector, speaker, unused input, ADC
      U cap[]={0,0,13,0x200102,0x300100,0x400100,0x400100,0x100001};
      *reply=cap[nid];
      return 1;
    }
    case 0xf000c:*reply=nid==5?65552:32;return 1;
    case 0xf1c00:*reply=variant==4?0x40100000:0x100000;return 1;
    case 0xf000e:*reply=nid==5?129:2;return 1;
    case 0xf0200:
      if (nid==3) *reply=variant==5?0x0404:0x0204;
      else if (nid==4) *reply=0x0307;
      else *reply=variant==6?0x8004:4;
      return 1;
    case 0xf0012:*reply=0x80103f;return 1;
    case 0x3b010:gain++;return 1;
    case 0x70101:selected++;return 1;
    case 0x37080:case 0x37120:amp++;return 1;
    case 0x20011:case 0x70610:tag++;return 1;
    case 0x70c02:case 0x70740:pin++;return 1;
    default:assert(0);return 0;
  }
}
#include "hda_codec.h"
static void route(void) {
  HdCodec c={0};
  assert(!hdProbe(&c,15));
  assert(hdProbe(&c,3) && c.length==4);
  assert(!memcmp(c.chain,(B[]){5,4,3,2},4));
  assert(selected==1 && amp==2 && gain==1 && pin==2 && tag==2);
  for (variant=1;variant<=6;variant++) {
    memset(&c,0,sizeof c);
    assert(!hdProbe(&c,3));
  }
  HdNode w={0};
  assert(!hdExpand(&w,0x83,0x80));
  assert(hdExpand(&w,10,128) && hdExpand(&w,0x800d,0x8000));
  assert(!memcmp(w.link,(B[]){10,11,12,13},4));
  assert(!hdExpand(&w,0x8c,128) && !hdExpand(&w,0xfd,128));
  assert(!hdExpand(&w,0x8000|128,0x8000));
  assert(w.count==4);
}
static void put(B *p,U x) {
  for (U j=0;j<4;j++) p[j]=(B)(x>>(8*j));
}
static B recording[131072];
static short decoded[WAVE_MAX_FRAMES][2];
static void prepare(U n,U channels,U rate) {
  B *b=recording;
  memcpy(b,"RIFF....WAVEfmt ",16);
  put(b+4,n-8);
  put(b+16,16);
  put(b+20,1|(channels<<16));
  put(b+24,rate);
  put(b+28,2*channels*rate);
  put(b+32,2*channels|(16<<16));
  memcpy(b+36,"data",4);
  put(b+40,n-44);
}
static void pcm(void) {
  Wave w;
  for (U channel=1;channel<=2;channel++)
    for (U hz=8000;hz<=48000;hz+=125) {
      prepare(124,channel,hz);
      assert(waveOpen(&w,recording,124));
      assert(w.channels==channel && w.rate==hz);
      assert(w.output==40/channel*48000/hz);
      assert(waveDecode(&w,decoded,WAVE_MAX_FRAMES,89)==w.output);
      assert(!waveDecode(&w,decoded,w.output-1,89));
      assert(!waveDecode(&w,decoded,w.output,101));
    }
  for (U i=0;i<124;i++) assert(!waveOpen(&w,recording,i));
  prepare(124,1,7999);
  assert(!waveOpen(&w,recording,124));
  prepare(124,1,48001);
  assert(!waveOpen(&w,recording,124));
  prepare(124,3,16000);
  assert(!waveOpen(&w,recording,124));
  prepare(126,2,16000);
  assert(!waveOpen(&w,recording,126));
  prepare(131070,1,8000);
  assert(waveOpen(&w,recording,131070));
  assert(waveDecode(&w,decoded,WAVE_MAX_FRAMES,100)==393078);
  assert(!waveOpen(&w,recording,131072));
  for (U n=0;n<128;n++) {
    prepare(124,1,8000);
    put(recording+40,n);
    if (n==80) continue;
    assert(!waveOpen(&w,recording,124));
  }
  // Odd-sized ancillary chunk before an aligned block of silence.
  prepare(124,1,8000);
  memmove(recording+46,recording+36,88);
  memcpy(recording+36,"JUNK",4);
  put(recording+40,1);
  put(recording+4,126);
  assert(waveOpen(&w,recording,134) && w.frames==40);
  put(recording+40,0xffffffff);
  assert(!waveOpen(&w,recording,134));
}
int main(void) {
  route();
  pcm();
  puts("PASS HD Audio codec routes, cycle rejection, range expansion, PCM16 limits and resampling");
}
