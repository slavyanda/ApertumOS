#define APERTUM_VM
#include "font.h"
int _fltused = 0;
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
void *memset(void *p, int v, L n) {
  B *q = p;
  while (n--)
    *q++ = v;
  return p;
}
void *memcpy(void *p, const void *s, L n) {
  B *q = p;
  const B *r = s;
  while (n--)
    *q++ = *r++;
  return p;
}
L strlen(const char *s) {
  L n = 0;
  while (s[n])
    n++;
  return n;
}
int memcmp(const void *p, const void *q, L n) {
  const B *a = p, *b = q;
  for (L i = 0; i < n; i++)
    if (a[i] != b[i])
      return a[i] - b[i];
  return 0;
}
#include "bsd_lib.h"
void *memmove(void *p, const void *q, L n) {
  B *a = p;
  const B *b = q;
  if ((L)a < (L)b)
    return memcpy(p, q, n);
  while (n) {
    n--;
    a[n] = b[n];
  }
  return p;
}
typedef L (*Fn)(void *, ...);
typedef struct {
  U ver, w, h, format, mask[4], pitch;
} Info;
typedef struct {
  U count, current;
  Info *i;
  L size;
  U *fb;
  L bytes;
} Mode;
typedef struct {
  Fn query, set, blt;
  Mode *m;
} GOP;
static U *video, pitch, swapRGB;
static B map[512 * 1024];
static L ram;
static void kernel(void);
static inline void out(U port, B v) {
  asm volatile("outb %0,%w1" ::"a"(v), "Nd"(port));
}
static inline B in(U port) {
  B v;
  asm volatile("inb %w1,%0" : "=a"(v) : "Nd"(port));
  return v;
}
static inline void out32(U port, U value) {
  asm volatile("outl %0,%w1" ::"a"(value), "Nd"(port) : "memory");
}
static inline U in32(U port) {
  U value;
  asm volatile("inl %w1,%0" : "=a"(value) : "Nd"(port) : "memory");
  return value;
}
static inline U pciRead(U addr) {
  out32(0xcf8, addr);
  return in32(0xcfc);
}

typedef void (*Reset)(U, L, L, void *);
#include "acpi.h"
static Reset resetSystem;
#include "display.h"
#include "svga.h"
#ifdef APERTUM_SETUP
#include "bootconsole.h"
#include "setup.h"
#include "bootui.h"
#elif defined(APERTUM_DISK_MENU)
static void vmBootMenu(void *table, Fn *bs);
#endif
L boot(void *image, void *table) {
  powerInit(table);
  resetSystem = *(Reset *)(*(B **)((B *)table + 88) + 104);
  Fn *bs = *(Fn **)((B *)table + 96);

#ifdef APERTUM_SETUP
  bootMenu(table, bs);
#endif
  if (!displayInit(bs, table))
    return 3;
#ifdef APERTUM_DISK_MENU
  vmBootMenu(table, bs);
  if (requestedWidth && (W != requestedWidth || H != (requestedWidth == 1024 ? 768 : 720))) {
    bs[9](buf[0]);
    if (!displayInit(bs, table))
      return 3;
  }
#endif
  for (int k = 0; k < 4; k++) {
    L len = sizeof map, key, step;
    U ver;
    if (bs[7](&len, map, &key, &step, &ver))
      return 3;
    if (!bs[29](image, key)) {
      asm volatile("cli");
      for (L a = 0; a < len; a += step)
        if (*(U *)(map + a) == 7)
          ram += *(L *)(map + a + 24);
      kernel();
    }
  }
  return 3;
}
void machinePower(int off) {
  asm volatile("cli");
  if (off && pmPort)
    asm volatile("outw %w0,%w1" ::"a"(sleepValue), "d"(pmPort));
  if (resetSystem)
    resetSystem(off ? 2 : 0, 0, 0, 0);
  if (!off)
    out(100, 254);
  asm volatile("sti");
}
#include "desktop.h"
#ifdef APERTUM_DISK_MENU
#include "vmbootui.h"
#endif
// i8042, translated scan set 1. Polling keeps firmware IRQ vectors unused.
static void ready() {
  for (int i = 0; i < 100000 && (in(100) & 2); i++)
    ;
}
static void ctl(B c) {
  ready();
  out(100, c);
}
static void send(B c) {
  ready();
  out(96, c);
}
static int readps() {
  for (int i = 0; i < 100000; i++)
    if (in(100) & 1)
      return in(96);
  return -1;
}
static void ps2() {
  ctl(0xad);
  ctl(0xa7);
  for (int i = 0; i < 128 && (in(100) & 1); i++)
    in(96);
  ctl(0x20);
  int cfg = readps();
  ctl(0x60);
  send((cfg & 12) | 64);
  ctl(0xae);
  ctl(0xa8);
  send(244);
  readps();
  ctl(212);
  send(246);
  readps();
  ctl(212);
  send(243);
  if (readps() == 250) {
    ctl(212);
    send(200);
    readps();
  }
  ctl(212);
  send(244);
  readps();
}
static int rtc(int r) {
  out(112, r);
  int a = in(113);
  return (a >> 4) * 10 + (a & 15);
}
#include "timer.h"
static void kernel() {
  if (!safeBoot)
    svgaInit();
  ps2();
  init();
  timer_init();
  if (ethernetInit())
    startDhcp();
  int idx = 0, last = -1, dirty = 1;
  B p[3];
  for (;;) {
    int ox = mx, oy = my, commit = 0;
    for (int n = 0; n < 128; n++) {
      int s = in(100);
      if (!(s & 1))
        break;
      B a = in(96);
      if (s & 32) {
        if (!idx && !(a & 8))
          continue;
        p[idx++] = a;
        if (idx == 3) {
          idx = 0;
          int buttons = p[0] & 3;
          commit |= buttons != held;
          mouse(p[1] - ((p[0] & 16) ? 256 : 0), ((p[0] & 32) ? 256 : 0) - p[2],
                buttons);
          dirty |= buttons || commit;
        }
      } else {
        key(a);
        commit = 1;
        dirty = 1;
      }
    }
    static L prior, frame;
    static int repaint;
    if (prior != ticks || ticks < 4) {
      prior = ticks;
      runtimeClock++;
      repaint |= schedule();
      repaint |= netPoll();
    }
    int sec = rtc(0);
    static L lastAnimation;
    int animated = 0;
    if (runtimeClock != lastAnimation) {
      lastAnimation = runtimeClock;
      animated = animate();
    }
    int moved = mx != ox || my != oy;
    if (moved && !held && !lock)
      dirty |= hoverChanged(ox, oy) ||
               (front() == PAINT && hit(canvasX, canvasY, CW, CH));
    if (!displayValid || dirty || animated || last != sec ||
        (repaint && runtimeClock - frame >= 2)) {
      frame = runtimeClock;
      int moving = displayValid && moved && !commit && !animated && !repaint &&
                   last == sec;
      last = sec;
      if (commit)
        syncVolume();
      repaint = 0;
      draw(rtc(4), rtc(2), sec, moving);
      dirty = 0;
    } else if (moved && !lock)
      pointerFrame();
    if (ticks > 3)
      asm volatile("hlt");
    else
      for (int i = 0; i < 3000; i++)
        asm volatile("pause");
  }
}
