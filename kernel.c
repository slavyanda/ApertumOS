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

typedef void (*Reset)(U, L, L, void *);
#include "acpi.h"
static Reset resetSystem;
static inline U pciRead(U addr) {
  U v;
  asm volatile("outl %0,%%dx" ::"a"(addr), "d"(0xcf8));
  asm volatile("inl %%dx,%0" : "=a"(v) : "d"(0xcfc));
  return v;
}
static U checksum(const void *data, U n) {
  const B *p = data;
  U c = ~0u;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++)
      c = (c >> 1) ^ (0xedb88320u & -(c & 1));
  }
  return ~c;
}
#include "storage.h"
#include "display.h"
#if defined(APERTUM_SETUP) || defined(APERTUM_DISK_MENU)
#include "bootconsole.h"
#endif
#ifdef APERTUM_SETUP
#include "setup.h"
#endif
#if defined(APERTUM_SETUP) || defined(APERTUM_DISK_MENU)
#include "bootui.h"
#endif
static void tabletProbe(Fn *);
static U tabBase;
L boot(void *image, void *table) {
  powerInit(table);
  resetSystem = *(Reset *)(*(B **)((B *)table + 88) + 104);
  Fn *bs = *(Fn **)((B *)table + 96);

#if defined(APERTUM_SETUP) || defined(APERTUM_DISK_MENU)
  bootMenu(table,bs);
#ifdef APERTUM_DISK_MENU
  identifyBootDisk(bs,image);
#endif
#endif
  if (!displayInit(bs, table))
    return 3;
  tabletProbe(bs);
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
#include "ps2.h"
#include "desktop.h"
static int rtc(int r) {
  out(112, r);
  int a = in(113);
  return (a >> 4) * 10 + (a & 15);
}
#include "timer.h"
#include "tablet.h"
static void kernel() {
  videoTakeover();
  ps2();
  init();
  timer_init();
  tabletInit();
  if (ethernetInit())
    startDhcp();
  int idx = 0, last = -1, dirty = 1;
  B p[4];
  for (;;) {
    int ox = mx, oy = my, commit = 0;
    for (int n = 0; n < 128; n++) {
      int s = in(100);
      if (!(s & 1))
        break;
      B a = in(96);
      if (s & 0xc0) {idx=0; continue;}
      if (s & 32) {
        if (!idx && !(a & 8))
          continue;
        p[idx++] = a;
        if (idx == mouseBytes) {
          idx = 0;
          int buttons = p[0] & 3;
          commit |= buttons != held;
          int x=(p[0]&64)?0:p[1]-((p[0]&16)?256:0);
          int y=(p[0]&128)?0:((p[0]&32)?256:0)-p[2];
          mouse(x,y,buttons);
          int wheel=mouseBytes==4 ? ((int)(p[3]&15)^8)-8 : 0;
          if(wheel){ mouseWheel(wheel); dirty=1; }
          dirty |= buttons || commit;
        }
      } else {
        key(a);
        commit = 1;
        dirty = 1;
      }
    }
    tabletPoll(&dirty,&commit);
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
    if (dirty || animated || last != sec ||
        (repaint && runtimeClock - frame >= 2)) {
      frame = runtimeClock;
      int moving = moved && !commit && !animated && !repaint && last == sec;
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
