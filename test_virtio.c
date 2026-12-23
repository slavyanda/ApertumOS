// Device-independent tests for event ordering and the split virtqueue.
#include <assert.h>
#include <stdio.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { W = 1280, H = 800 };
static int clamp(int x,int a,int b) { return x < a ? a : x > b ? b : x; }
static U pciRead(U addr) { (void)addr; return ~0u; }
static void out32(U port,U v) { (void)port; (void)v; assert(0); }
#include "pointer_sample.h"
#include "virtio_input.h"

static void submit(ViEvent e) {
  U pos = viQueue.used % VI_COUNT;
  U id = VI_COUNT - 1 - pos;
  viQueue.event[id] = e;
  viQueue.complete[pos] = (ViUsed){id, sizeof e};
  ++viQueue.used;
}

int main(void) {
  ViCommon c = {.status=15};
  Vi16 kick = 99;
  viInit();
  assert(!vi.common);
  vi.common = &c;
  vi.notify = &kick;
  viMaxX = viMaxY = 32767;
  viNext = viQueue.used = 65534;
  viQueue.available = 62;
  PointerSample sample;
  submit((ViEvent){3,0,16384});
  submit((ViEvent){3,1,32767});
  assert(!viPoll(&sample) && viNext == 0 && !kick);
  assert(viQueue.available == 64 && viQueue.slots[62] == 1 && viQueue.slots[63] == 0);
  submit((ViEvent){1,0x110,1});
  submit((ViEvent){0});
  submit((ViEvent){3,1,-1});
  submit((ViEvent){0});
  assert(viPoll(&sample) && sample.absolute && sample.buttons==1);
  assert(sample.x==640 && sample.y==799);
  assert(viPoll(&sample) && sample.x==640 && !sample.y && sample.buttons==1);
  submit((ViEvent){1,0x110,0});
  submit((ViEvent){2,8,1});
  submit((ViEvent){0});
  assert(viPoll(&sample) && !sample.absolute && !sample.buttons && sample.wheel==-1);
  assert(!viPoll(&sample));
  viQueue.complete[viNext % VI_COUNT] = (ViUsed){VI_COUNT,8};
  ++viQueue.used;
  assert(viPoll(&sample) && !vi.common && !c.status && !sample.buttons);
  puts("PASS VirtIO SYN_REPORT, bounds, wheel, queue wrap and invalid completion");
}
