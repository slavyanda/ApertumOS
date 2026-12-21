#include "font.h"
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

typedef void (*Reset)(U, L, L, void *);
#include "acpi.h"
static Reset resetSystem;
L boot(void *image, void *table) {
  powerInit(table);
  resetSystem = *(Reset *)(*(B **)((B *)table + 88) + 104);
  Fn *bs = *(Fn **)((B *)table + 96);

  U id[] = {0x9042a9de, 0x4a3823dc, 0xde7afb96, 0x6a5180d0};
  GOP *g = 0;
  if (bs[40](id, 0, &g))
    return 3;
  for (U j = 0; j < g->m->count; j++) {
    Info *i;
    L len;
    if (!g->query(g, j, &len, &i) && i->w == 1024 && i->h == 768 &&
        i->format < 2 && !g->set(g, j))
      break;
  }
  Info *i = g->m->i;
  if (i->w < 1024 || i->h < 768 || i->format > 1)
    return 3;
  pitch = i->pitch;
  swapRGB = !i->format;
  video = g->m->fb + (i->h - 768) / 2 * pitch + (i->w - 1024) / 2;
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
  ps2();
  init();
  timer_init();
  int idx = 0, last = -1, dirty = 1;
  B p[3];
  for (;;) {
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
          mouse((signed char)p[1], -(signed char)p[2], p[0] & 1);
          dirty = 1;
        }
      } else {
        key(a);
        dirty = 1;
      }
    }
    static L prior, frame;
    static int repaint;
    if (prior != ticks || ticks < 4) {
      prior = ticks;
      runtimeClock++;
      repaint |= schedule();
    }
    int sec = rtc(0);
    if (dirty || last != sec || (repaint && runtimeClock - frame >= 5)) {
      frame = runtimeClock;
      repaint = 0;
      last = sec;
      if (dirty)
        syncVolume();
      draw(rtc(4), rtc(2), sec);
      dirty = 0;
    }
    if (ticks > 3)
      asm volatile("hlt");
    else
      for (int i = 0; i < 3000; i++)
        asm volatile("pause");
  }
}
