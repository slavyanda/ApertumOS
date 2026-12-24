#define APERTUM_VM
#define APERTUM_VIRTIO_GPU
#define APERTUM_AFS4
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
static B map[512 * 1024] __attribute__((aligned(8)));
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

#define APERTUM_SMP
#include "acpi.h"
#include "smp_boot.h"
#ifdef APERTUM_SETUP
typedef void (*Reset)(U, L, L, void *);
static Reset resetSystem;
#endif
#include "display.h"
#include "pages.h"
#include "paging.h"
#include "svga.h"
#ifdef APERTUM_SETUP
#include "bootconsole.h"
#include "setup.h"
#endif
static int vmBootGraphics(void *table, Fn *bs);
#ifndef APERTUM_LIVE
static void apuFirmware(void *image,Fn *bs);
#endif
L boot(void *image, void *table) {
  powerInit(table);
#ifdef APERTUM_SETUP
  resetSystem = *(Reset *)(*(B **)((B *)table + 88) + 104);
#endif
  L cr4;
  asm volatile("movq %%cr4,%0" : "=r"(cr4));
  if (cr4 & (1u << 12)) return 3; // no 5-level paging yet
  Fn *bs = *(Fn **)((B *)table + 96);

#ifndef APERTUM_LIVE
  apuFirmware(image,bs);
#endif
  if (!vmBootGraphics(table, bs))
    return 3;
  if (!safeBoot) apReserve(bs);
  for (int k = 0; k < 4; k++) {
    L len = sizeof map, key, step;
    U ver;
    if (bs[7](&len, map, &key, &step, &ver))
      return 3;
    if (len > sizeof map || !validMap(map, len, step)) return 3;
    if (!bs[29](image, key)) {
      asm volatile("cli");
      if (!memoryInit(map, len, step)) {
        for (U i = 0; i < pitch * 12; ++i) video[i] = 0xc01818;
        for (;;) asm volatile("hlt");
      }
      ram = frameTotal;
      enterKernel((L)kernelRoot, stackBase + (STACK_PAGES + 1) * PAGE_BYTES,
                  &gdtr, kernel);
    }
  }
  return 3;
}
void machinePower(int off) {
  asm volatile("cli");
  if (off && pmPort)
    asm volatile("outw %w0,%w1" ::"a"(sleepValue), "d"(pmPort));
  if (!off) {
    out(0xcf9, 2);
    out(0xcf9, 6);
    out(100, 254);
  }
  asm volatile("sti");
}
#include "ps2.h"
#include "pointer_sample.h"
int clamp(int, int, int);
#include "virtio_input.h"
#include "timer.h"
#include "smp.h"
#define APERTUM_USER_MODE
#include "user_mode.h"
#define APERTUM_PARALLEL
#include "user_parallel.h"
#define APERTUM_NATIVE
#include "native_space.h"
#define APERTUM_ASYNC
#include "block.h"
#include "disk_pci.h"
#include "virtio_gpu.h"
static int streamCanOffload(Drive *d) {
  return smpOnline>1 && (d->request==ahciIO || d->request==nvIO || d->request==vbIO);
}
#include "xhci.h"
#include "desktop.h"
#include "xhci_hid.h"
#include "fat_exchange.h"
#include "apu_native.h"
#include "hardware_report.h"
#include "bootpicker.h"
#include "efi_pointer.h"
#include "boot_pointer.h"
#include "vmbootui.h"
#ifdef APERTUM_SETUP
#include "bootui.h"
#endif
static int vmBootGraphics(void *table, Fn *bs) {
  int graphics = displayInit(bs, table);
#ifdef APERTUM_SETUP
  bootMenu(table, bs, graphics);
#else
  if (!graphics) {
    // VirtIO GPU without a linear GOP (e.g. virtio-gpu-pci) cannot show
    // the firmware picker. Stage a 1280x800 desktop for the native driver.
    if (!vgLocate(0)) return 0;
    U *base=0;
    W=preferredW=1280;
    H=preferredH=800;
    surfaceBytes=(L)W*H*4;
    if (bs[8]((void *)2,surfaceBytes*5,&base) || !base) return 0;
    for (int j=0;j<H;j++) buf[j]=base+j*W;
    wall=base+W*H;
    presented=wall+W*H;
    underWindow=presented+W*H;
    video=underWindow+W*H;
    pitch=W;
    vgStaged=1;
    return 1;
  }
  vmBootMenu(table, bs);
#endif
  return displayBootMode(bs, table, graphics);
}
static int rtc(int r) {
  out(112, r);
  int a = in(113);
  return (a >> 4) * 10 + (a & 15);
}
static void kernel() {
  if (!safeBoot)
    svgaInit();
  ps2();
  timer_init();
  if (!safeBoot && !svgaFifo) vgInit();
  userInit();
  userSelfTest();
  smpStart();
  userParallelInit();
  xInit();
  xDiscoverAll();
  storagePCI();
  init();
#ifdef APERTUM_INSTALLER
  if (ssdRequested) ssdOpen();
#endif
  viPending.x = mx;
  viPending.y = my;
  viInit();
  int psButtons = 0;
  servicesInit();
  int last = -1, dirty = 1;
  for (;;) {
    int ox = mx, oy = my, commit = 0;
    for (int n = 0; n < 128; n++) {
      int s = in(100);
      if (s == 255 || !(s & 1))
        break;
      B a = in(96);
      if (s & 32) {
        int x, y, buttons, wheel;
        if (psDecode(&psMouse, s, a, ticks, &x, &y, &buttons, &wheel)) {
          psButtons = buttons;
          buttons |= viButtons | xButtons();
          commit |= buttons != held;
          mouse(x, y, buttons);
          dirty |= buttons || commit;
          dirty |= pointerScroll(wheel);
        }
      } else if (!(s & 0xc0)) {
        int scan=psScanCode(a);
        if (!scan) continue;
        key(scan);
        commit = 1;
        dirty = 1;
      }
    }
    PointerSample sample;
    for (int n = 0; n < 32 && viPoll(&sample); ++n) {
      viButtons = sample.buttons;
      int buttons = psButtons | viButtons | xButtons();
      commit |= buttons != held;
      if (sample.absolute) pointerAt(sample.x, sample.y, buttons);
      else if (buttons != held) mouse(0, 0, buttons);
      dirty |= buttons || commit;
      dirty |= pointerScroll(sample.wheel);
    }
    if (xPoll(psButtons | viButtons)) commit = dirty = 1;
    dirty |= fileScrollTick();
    dirty |= streamTick();
    if (repeatDelete()) commit = dirty = 1;
#ifdef APERTUM_INSTALLER
    dirty |= ssdTick();
#endif
    if (systemDrive && systemDrive->failed) {
      mounted = 0;
      ioError = 1;
    }
    static L prior, frame;
    static int repaint;
    if (prior != ticks || ticks < 4) {
      prior = ticks;
      runtimeClock++;
      docScrollTick();
      audioPoll();
      repaint |= serviceTick();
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
#ifdef APERTUM_INSTALLER
    if (ssdStage==SSD_SCAN || ssdStage==SSD_WRITE) continue;
#endif
    if (streamActive()) {
      // Local pieces are already complete. An AP wakes the BSP on
      // completion, and timer IRQs keep the desktop responsive meanwhile.
      if (streamTicket) smpWait(streamTicket);
      continue;
    }
    if (ticks > 3)
      asm volatile("hlt");
    else
      for (int i = 0; i < 3000; i++)
        asm volatile("pause");
  }
}
