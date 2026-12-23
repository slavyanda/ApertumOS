/* Host smoke check: cc -std=c17 test_video.c -o video-test && ./video-test */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
typedef L (*Fn)(void *, ...);
static int W = 1024, H = 720, displayValid;
static int safeBoot;
static U requestedWidth;
static U pitch = 1024, swapRGB, *video, requestedReg, lastTrace;
static U frame[3840 * 2160], wallpaper[3840 * 2160], *buf[] = {frame}, *wall = wallpaper;

static U pciRead(U addr) { (void)addr; return ~0u; }
static U in32(U port) { (void)port; return 0; }
static void out32(U port, U value) {
  if (port == 0x1000)
    requestedReg = value;
  else if (requestedReg == 45)
    lastTrace = value;
}

#include "svga.h"

static int min(int a, int b) { return a < b ? a : b; }
static int length(const char *s) { return (int)strlen(s); }
static void copy(char *dst, const char *src) { strcpy(dst, src); }
static char *num(int n) { static char s[16]; snprintf(s, sizeof s, "%d", n); return s; }
static U mix(U a, U b, int t) { return t > 0 ? b : a; }
static void box(int x, int y, int w, int h, U color) {
  (void)color;
  assert(x >= 0 && y >= 0 && x + w <= W && y + h <= H);
}
static void dot(int x, int y, U color) {
  box(x, y, 1, 1, color);
}
static void glass(int x, int y, int w, int h, int r, U color, int alpha) {
  (void)r;
  (void)alpha;
  box(x, y, w, h, color);
}
static int text(int x, int y, U color, const char *label, int scale) {
  box(x, y, (int)strlen(label) * 9 * scale, 18 * scale, color);
  return x + (int)strlen(label) * 9 * scale;
}
static void presentDisplay(int l, int t, int r, int b) {
  box(l, t, r - l, b - t, 0);
  displayValid = 1;
}

#include "bootpicker.h"
static int mx, my;
static int clamp(int x, int lo, int hi) { return x < lo ? lo : min(x, hi); }
static void colors(void) {}
static void pointerFrame(void) {}
#include "efi_pointer.h"
#include "boot_pointer.h"
#include "vmbootui.h"

static int chooseSafe, waits, reads, closed;
static L openTimer(void *type, ...) {
  assert(type == (void *)0x80000000u);
  va_list args;
  va_start(args, type);
  assert(va_arg(args, L) == 0);
  assert(!va_arg(args, void *));
  assert(!va_arg(args, void *));
  *va_arg(args, void **) = &closed;
  va_end(args);
  return 0;
}
static L startTimer(void *timer, ...) {
  assert(timer == &closed);
  return 0;
}
static L waitEvent(void *count, ...) {
  va_list args;
  va_start(args, count);
  void **events = va_arg(args, void **);
  L *index = va_arg(args, L *);
  va_end(args);
  assert(events[0] == &reads);
  assert(count == (void *)(L)(chooseSafe && waits ? 1 : 2));
  assert(waits++ < 3);
  *index = chooseSafe ? 0 : 1;
  return 0;
}
static L keyEvent(void *input, ...) {
  va_list args;
  va_start(args, input);
  unsigned short *key = va_arg(args, unsigned short *);
  va_end(args);
  if (reads++ < 2)
    key[0] = 4;
  else
    key[1] = '\r';
  return 0;
}
static L closeTimer(void *timer, ...) {
  assert(timer == &closed);
  closed++;
  return 0;
}

int main(void) {
  BootInput input = {0, keyEvent, &reads};
  void *table[13] = {[6] = &input};
  Fn bs[41] = {[10] = openTimer, [11] = startTimer, [12] = waitEvent, [14] = closeTimer};
  BootPointer cursor = bootPointerInit(table);
  int selected = 0, left = bootLeft(6,1), top = bootTop(1);
  assert(bootTile(6,left-1,top)==-1 && bootTile(6,left+132,top)==-1);
  assert(bootTile(6,left+144,top)==1 && bootTile(6,left,top+138)==-1);
  PointerSample hit = {.absolute=1,.x=left+150,.y=top+20,.buttons=1};
  assert(bootSample(&cursor,6,&selected,&cursor.pressed[0],0,hit)==PICK_MOVE);
  assert(selected==1);
  hit.x+=144;
  hit.buttons=0;
  assert(bootSample(&cursor,6,&selected,&cursor.pressed[0],1,hit)==PICK_MOVE);
  assert(selected==2);
  hit.buttons=1;
  assert(bootSample(&cursor,6,&selected,&cursor.pressed[0],0,hit)==PICK_MOVE);
  hit.buttons=0;
  assert(bootSample(&cursor,6,&selected,&cursor.pressed[0],1,hit)==PICK_SELECT);
  vmBootMenu(table, bs);
  assert(!safeBoot && !requestedWidth && !displayValid && waits == 3 && closed == 1);
  chooseSafe = 1;
  waits = 0;
  vmBootMenu(table, bs);
  assert(safeBoot && requestedWidth == 1024 && !displayValid && waits == 3 && closed == 2);
  W = 3840;
  H = 2160;
  waits = reads = 0;
  vmBootMenu(table, bs);
  assert(safeBoot && requestedWidth == 1024 && !displayValid && waits == 3 && closed == 3);

  svgaInit();
  assert(!svgaFifo);
  U ring[512] = {0};
  svgaFifo = ring;
  svgaPort = 0x1000;
  svgaFirst = 64;
  svgaLast = sizeof ring;
  ring[FIFO_NEXT] = ring[FIFO_STOP] = svgaLast - 8;
  svgaDamage = 1;
  assert(svgaUpdate(7, 9, 20, 33));
  assert(ring[510] == SVGA_UPDATE && ring[511] == 7);
  assert(ring[16] == 9 && ring[17] == 13 && ring[18] == 24);
  assert(ring[FIFO_NEXT] == svgaFirst + 12);
  assert(svgaPointer(22, 33, 1, 0xffffff, 0x102030));
  assert(ring[19] == SVGA_DEFINE_ALPHA && ring[25] == 0xff102030);
  assert(ring[FIFO_CURSOR_ON] && ring[FIFO_CURSOR_X] == 22 && ring[FIFO_CURSOR_Y] == 33);
  assert(svgaPointer(22, 33, 0, 0xffffff, 0x102030) && !ring[FIFO_CURSOR_ON]);
  ring[FIFO_STOP] = ring[FIFO_NEXT] + 4; // Only the required gap remains.
  displayValid = 1;
  assert(!svgaUpdate(0, 0, 20, 20));
  assert(!svgaDamage && !displayValid && lastTrace == 1);
}
