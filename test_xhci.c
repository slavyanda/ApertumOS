// Exercise the real TRB, descriptor and HID code. PCI and DMA are isolated
// from the host. No instruction here accesses a real controller.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { PAGE_BYTES=4096, DMA_TOP=1<<20, W=1280, H=800 };
static volatile L ticks;
static U pciRead(U addr) { (void)addr; return ~0u; }
static int mapDevice(L base, L bytes) { (void)base; (void)bytes; return 0; }
static void *newPages(U n, U alignment, U limit) {
  assert(n && alignment == 1 && limit == DMA_TOP);
  return calloc(n, PAGE_BYTES);
}
static U released;
static int dropPages(void *p) { ++released; free(p); return 1; }

#include "pointer_sample.h"
#include "block.h"
#include "xhci.h"
static int held, logKeys[64], length;
static void key(int code) {
  assert(length < 64);
  logKeys[length++] = code;
}
static void mouse(int x, int y, int buttons) { (void)x; (void)y; held = buttons; }
static void pointerAt(int x, int y, int buttons) { mouse(x, y, buttons); }
static int pointerScroll(int delta) { return !!delta; }
#include "xhci_hid.h"

static XTrb events[X_TRBS], commands[X_TRBS];
static U runtime[8], bells[9];
static L dcbaa[9];

static void rings(void) {
  XRing r = { commands, 0, 1 };
  xh.runtime = runtime;
  xh.events = (XRing){events, 0, 1};
  XTrb output;
  for (int pass = 0; pass < 3; pass++) {
    U cycle = !(pass & 1);
    for (U i = 0; i < X_TRBS-1; i++) {
      assert(xPush(&r, i, 42, X_NORMAL<<10) == (L)(commands+i));
      assert(commands[i].parameter == i && commands[i].status == 42);
      assert(commands[i].control == ((X_NORMAL<<10) | cycle));
    }
    assert(commands[255].control == ((X_LINK<<10) | 2 | cycle));
    assert(commands[255].parameter == (L)commands && !r.index && r.cycle != cycle);
    for (U i = 0; i < X_TRBS; i++) {
      assert(!xPop(&output));
      xStore(events+i, i, X_SUCCESS<<24, (X_COMPLETE<<10) | cycle);
      assert(xPop(&output) && output.parameter == i);
      L next = ((L)runtime[7] << 32) | runtime[6];
      assert(next == ((L)(events + (i+1)%X_TRBS) | 8));
    }
    assert(!xh.events.index && xh.events.cycle != cycle);
  }
  assert(!xPop(&output));
}

static void descriptors(void) {
  B cfg[] = {9,2,34,0,1,1,0,128,50, 9,4,0,0,1,3,1,2,0,
             9,33,17,1,0,1,34,57,0, 7,5,129,3,8,0,10};
  XDevice d = {.speed=1};
  U report;
  assert(xInterface(&d, cfg, sizeof cfg, &report));
  assert(d.dci == 3 && d.kind == X_POINTER && d.interval == 6 && report == 57);
  d.speed = 3;
  cfg[16] = 1;
  assert(xInterface(&d, cfg, sizeof cfg, &report) && d.kind == X_KEYBOARD && d.interval == 9);
  for (U n = 0; n < sizeof cfg; n++) {
    cfg[2] = n;
    assert(!xInterface(&d, cfg, n, &report));
  }
  cfg[2] = sizeof cfg;
  B invalid[][2] = {{2,35},{4,0},{9,0},{14,8},{18,255},{27,9},{29,1},{30,2},
                    {31,7},{31,65},{32,1},{33,0},{33,17}};
  for (U i=0; i<sizeof invalid / sizeof *invalid; i++) {
    B *field = cfg+invalid[i][0], saved = *field;
    *field = invalid[i][1];
    assert(!xInterface(&d, cfg, sizeof cfg, &report));
    *field = saved;
  }
}

static void keyboard(void) {
  XDevice k = {.kind=X_KEYBOARD};
  B shiftA[8] = {2,0,4,4}, rollover[8] = {0,0,1,1,1,1,1,1};
  assert(xKeyboard(&k, shiftA));
  assert(!xKeyboard(&k, shiftA) && !xKeyboard(&k, rollover));
  assert(length == 2 && logKeys[0] == 42 && logKeys[1] == 30);
  assert(!xKeyboard(&k, (B[8]){32,0,4}) && k.keys[0] == 32); // right Shift still held
  assert(length == 2);
  assert(xKeyboard(&k, (B[8]){1,0,6}));
  assert(length == 6 && logKeys[2] == (30|128) && logKeys[3] == (42|128) &&
         logKeys[4] == 29 && logKeys[5] == 46);
  xRelease(&k);
  assert(length == 8 && logKeys[6] == (46|128) && logKeys[7] == (29|128));
  assert(!xKeyboard(&k, (B[8]){1}) && logKeys[8]==29);
  assert(xKeyboard(&k, (B[8]){1,0,76}) && logKeys[9]==83);
  assert(!xKeyboard(&k, (B[8]){0}) && length==12 &&
         logKeys[10]==(83|128) && logKeys[11]==(29|128));
  assert(!xKeyboard(&k, (B[8]){128}) && logKeys[12]==91);
  assert(xKeyboard(&k, (B[8]){0}) && logKeys[13]==219);
  assert(!xKeyboard(&k, (B[8]){4}) && logKeys[14]==56);
  assert(xKeyboard(&k, (B[8]){2}) && logKeys[15]==184 && logKeys[16]==42);
  assert(!xKeyboard(&k, (B[8]){66}) && logKeys[17]==56);
  assert(xKeyboard(&k, (B[8]){0}) && logKeys[18]==170 && logKeys[19]==184);
  assert(xScan(57)==58);
  assert(xScan(74)==71 && xScan(61) == 62 && xScan(82) == 72 && !xScan(255));
}

static void completions(void) {
  memset(&xh, 0, sizeof xh);
  memset(events, 0, sizeof events);
  xh.events = (XRing){events, 0, 1};
  xh.commands = (XRing){commands, 0, 1};
  xh.runtime = runtime;
  xh.doorbell = bells;
  xh.dcbaa = dcbaa;
  XDevice *d = xh.dev;
  *d = (XDevice){.slot=2, .dci=3, .queued=0x1000, .packet=8};
  XTrb e = {0x1000, (X_SHORT<<24) | 5, (2<<24) | (3<<16) | (X_TRANSFER<<10) | 1};
  e.control ^= 1<<24;
  xRoute(e);
  e.control ^= (1<<24) | (2<<16);
  xRoute(e);
  e.control ^= 2<<16;
  xRoute((XTrb){0x1020, e.status, e.control});
  assert(d->queued && !d->failed && !xh.completions);
  // An unrelated interrupt arrives before Disable Slot completes.
  events[0] = e;
  events[1] = (XTrb){0, X_SUCCESS<<24, (X_PORT<<10)|1};
  events[2] = (XTrb){(L)commands, X_SUCCESS<<24, (X_COMPLETE<<10)|1};
  assert(xCommand(X_DISABLE, 1, 0, NULL));
  assert(d->received == 3 && !d->queued && !d->failed && xh.changes);
  xRoute(e); // stale duplicate
  assert(xh.completions == 1);
  d->queued = e.parameter;
  e.status = (X_SUCCESS<<24) | 9;
  xRoute(e);
  assert(d->failed && xh.completions == 1);
  dcbaa[2] = (L)(d->pages = newPages(X_SLOT_PAGES,1,DMA_TOP));
  events[3] = (XTrb){(L)(commands+1), X_SUCCESS<<24, (X_COMPLETE<<10)|1};
  xRelease(d);
  assert(!dcbaa[2] && !d->slot && released == 1);
  // A failed Disable Slot leaves live DMA pages quarantined.
  d->slot = 2;
  dcbaa[2] = (L)(d->pages = newPages(X_SLOT_PAGES,1,DMA_TOP));
  events[4] = (XTrb){(L)(commands+2), 5<<24, (X_COMPLETE<<10)|1};
  xRelease(d);
  assert(dcbaa[2] && released == 1 && xh.fatal);
  free((void *)dcbaa[2]); // end of simulated machine
}

static void storage(void) {
  B config[] = {9,2,32,0,1,1,0,128,50, 9,4,0,0,2,8,6,80,0,
                7,5,129,2,0,2,0, 7,5,2,2,0,2,0};
  XDevice d = {.speed=3};
  assert(massInterface(&d,config,sizeof config));
  assert(d.kind==X_STORAGE && d.dci==3 && d.outDci==4 && d.packet==512);
  for (U n=0; n<sizeof config; ++n) {
    config[2]=n;
    assert(!massInterface(&d,config,n));
  }
  config[2]=sizeof config;
  config[27]=130;
  assert(!massInterface(&d,config,sizeof config));
  config[27]=2;
  config[16]=98; // UAS
  assert(!massInterface(&d,config,sizeof config));
  B cbw[31], csw[13]={'U','S','B','S',1};
  massCBW(cbw,7,0x2a,0x12345678,4096,0);
  assert(!memcmp(cbw,"USBC",4) && cbw[4]==7 && cbw[9]==16 && !cbw[12]);
  assert(cbw[14]==10 && cbw[15]==0x2a && massBE(cbw+17)==0x12345678 && cbw[23]==8);
  assert(massStatus(csw,1)==1 && massStatus(csw,2)==-1);
  csw[8]=1;
  assert(!massStatus(csw,1));
  csw[8]=0;
  csw[12]=1;
  assert(!massStatus(csw,1));
  csw[12]=2;
  assert(massStatus(csw,1)==-1);
  csw[0]=0;
  assert(massStatus(csw,1)==-1);
}

static void reports(void) {
  memset(&xh,0,sizeof xh);
  xh.doorbell = bells;
  B data[8] = {0};
  XDevice *d = xh.dev;
  *d = (XDevice){.slot=1, .kind=X_KEYBOARD, .dci=3, .packet=8, .data=data,
                 .interrupt={commands,0,1}};
  memset(events,0,sizeof events);
  xh.events=(XRing){events,0,1};
  xh.runtime=runtime;
  xCollect();  // Early firmware display, controller not started
  xh.running=1;
  int before=length;
  xListen(d);
  for (U i=0; i<X_KEYS; i++) {
    data[2] = 4+i;
    assert(d->queued);
    events[i]=(XTrb){d->queued, X_SUCCESS<<24, (1<<24)|(3<<16)|(X_TRANSFER<<10)|1};
    xCollect();
    assert(length==before); // No recursive input dispatch while rendering
    assert(d->keyCount == i+1);
  }
  assert(!d->queued);
  for (U i=0; i<X_KEYS; i++) assert(d->reports[i][2] == 4+i);
}

static void hubs(void) {
  B cfg[]={9,2,25,0,1,1,0,224,0,9,4,0,0,1,9,0,0,0,7,5,129,3,2,0,12};
  U report=42;
  XDevice root={.slot=1,.port=4,.speed=3,.ports=15};
  assert(xInterface(&root,cfg,sizeof cfg,&report) && root.kind==X_HUB);
  assert(!report && root.packet==2 && root.interval==11);
  cfg[16]=3;
  assert(!xInterface(&root,cfg,sizeof cfg,&report)); // SuperSpeed hub
  XDevice d={0};
  assert(!xHubPath(&d,&root,0,1) && !xHubPath(&d,&root,16,1));
  assert(xHubPath(&d,&root,15,3) && d.route==15 && !d.tt);
  memset(xHosts,0,sizeof xHosts);
  xCount=2;
  xHosts[0].dev[0].pressed=1;
  xHosts[1].dev[0].pressed=4;
  assert(xButtons()==5);
  xActive=xHosts+1;
  xCollect();
  assert(xActive==xHosts+1);
  XDevice *path=xh.dev;
  path[0]=root;
  for (U j=1;j<=X_DEPTH;j++) {
    assert(xHubPath(path+j,path+j-1,j,j==X_DEPTH?2:1));
    assert(path[j].depth==j && path[j].parent==j && path[j].tt==0x101);
    assert(xHubParent(path+j)==path+j-1);
    path[j].slot=j+1;
    path[j].kind=j==X_DEPTH?X_POINTER:X_HUB;
    path[j].ports=15;
  }
  assert(path[5].route==0x54321 && !xHubPath(&d,path+5,7,2));
  assert(!xHubPath(&d,path+1,3,3)); // No high-speed child of full-speed hub
  path[0].queued=123;
  xRoute((XTrb){123,X_SUCCESS<<24,(1<<24)|(3<<16)|(X_TRANSFER<<10)|1});
  assert(path[0].pending && xh.changes && !path[0].queued);
  path[5].pressed=2;
  xh.fatal=1;
  xRelease(path);
  for (U j=0;j<=X_DEPTH;j++) assert(!path[j].slot && !path[j].parent);
  assert(xButtons()==1);
  xActive=xHosts;
  XDevice failed={.slot=4,.host=1,.kind=X_STORAGE};
  assert(!massIO(&failed,BLOCK_FLUSH,0,0,0) && xActive==xHosts);
}

int main(void) {
  assert(!blockIO(0,0,1,0,0));
  xInit();
  xDiscoverAll();
  assert(!xCount);
  xCount=1;
  assert(!xh.running && !xPoll(0));
  rings();
  descriptors();
  storage();
  keyboard();
  reports();
  completions();
  hubs();
  puts("PASS xHCI hosts, hubs, TT routing, release, cycles, ERDP, HID descriptors, rollover, BOT, completions and DMA lifetime");
}
