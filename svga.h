#include "pci_bus.h"
// VMware SVGA II damage notifications and host-rendered alpha cursor.
// ponytail: the desktop still composites in RAM; add a GPU surface backend for 3D.
enum {
  SVGA_ID = 0, SVGA_ENABLE = 1, SVGA_WIDTH = 2, SVGA_HEIGHT = 3,
  SVGA_MAX_W = 4, SVGA_MAX_H = 5, SVGA_BPP = 7, SVGA_RED = 9,
  SVGA_GREEN = 10, SVGA_BLUE = 11, SVGA_PITCH = 12, SVGA_FB_OFFSET = 14,
  SVGA_VRAM_SIZE = 15, SVGA_CAPS = 17, SVGA_MEM_START = 18, SVGA_MEM_SIZE = 19,
  SVGA_CONFIG = 20, SVGA_SYNC = 21, SVGA_MEM_REGS = 30, SVGA_PITCH_LOCK = 32,
  SVGA_TRACES = 45,
  SVGA_ALPHA = 1 << 9, SVGA_EXT_FIFO = 1 << 15, SVGA_HW_PITCH_LOCK = 1 << 17,
  SVGA_HW_TRACES = 1 << 21,
  FIFO_MIN = 0, FIFO_MAX = 1, FIFO_NEXT = 2, FIFO_STOP = 3, FIFO_CAPS = 4,
  FIFO_PITCH_LOCK = 8, FIFO_CURSOR_ON = 9, FIFO_CURSOR_X = 10, FIFO_CURSOR_Y = 11,
  FIFO_CURSOR_COUNT = 12,
  FIFO_CURSOR_LAST = 13, FIFO_CURSOR_SCREEN = 15, FIFO_CURSOR_BYPASS = 1 << 4,
  SVGA_UPDATE = 1, SVGA_DEFINE_ALPHA = 22,
  POINTER_W = 11, POINTER_H = 21
};
static U svgaPort, svgaFirst, svgaLast;
static volatile U *svgaFifo;
static int svgaDamage, svgaCursorFailed;

static void svgaWrite(U reg, U value) {
  out32(svgaPort, reg);
  out32(svgaPort + 1, value);
}
static U svgaRead(U reg) {
  out32(svgaPort, reg);
  return in32(svgaPort + 1);
}

static int svgaSubmit(const U *cmd, U words) {
  U next = svgaFifo[FIFO_NEXT], stop = svgaFifo[FIFO_STOP];
  if ((next | stop) & 3 || next < svgaFirst || next >= svgaLast ||
      stop < svgaFirst || stop >= svgaLast)
    return 0;
  U free = stop > next ? stop - next : svgaLast - next + stop - svgaFirst;
  if (words >= free / 4) // Keep a gap so full and empty are distinguishable.
    return 0;
  while (words--) {
    svgaFifo[next / 4] = *cmd++;
    next += 4;
    if (next == svgaLast)
      next = svgaFirst;
  }
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  svgaFifo[FIFO_NEXT] = next;
  svgaWrite(SVGA_SYNC, 1);
  return 1;
}

static void svgaInit(void) {
  U width = W, height = H;
  if (pitch != width)
    return;
  for (U ordinal=0,dev;(dev=pciDevice(ordinal))!=0;ordinal++) {
    if (pciRead(dev) != 0x040515adu || (pciRead(dev + 4) & 3) != 3)
      continue;
    U io = pciRead(dev + 16), frame = pciRead(dev + 20), fifo = pciRead(dev + 24);
    U port = io & ~3u, address = fifo & ~15u;
    if (!(io & 1) || port < 0x100 || port > 0xfff0 || (frame & 7) ||
        (L)(frame & ~15u) != (L)video || (fifo & 7) || !address)
      continue;

    svgaPort = port;
    if (svgaRead(SVGA_CONFIG))
      continue;
    svgaWrite(SVGA_ID, 0x90000002u);
    U id = svgaRead(SVGA_ID), caps = svgaRead(SVGA_CAPS);
    U required = SVGA_ALPHA | SVGA_EXT_FIFO | SVGA_HW_PITCH_LOCK | SVGA_HW_TRACES;
    if (id != 0x90000002u || (caps & required) != required ||
        address != svgaRead(SVGA_MEM_START) ||
        width > svgaRead(SVGA_MAX_W) || height > svgaRead(SVGA_MAX_H) ||
        svgaRead(SVGA_VRAM_SIZE) < (L)pitch * height * 4)
      continue;
    U regs = svgaRead(SVGA_MEM_REGS), bytes = svgaRead(SVGA_MEM_SIZE);
    if (regs <= FIFO_CURSOR_LAST || regs > 1024 || bytes < 16384 ||
        bytes > 2 * 1024 * 1024 || (bytes & 3) || (L)address + bytes > (1ull << 32))
      continue;
#ifdef APERTUM_VM
    if (!mapDevice(address, bytes)) continue;
#endif
    volatile U *ring = (volatile U *)(L)address;
    if (!(ring[FIFO_CAPS] & FIFO_CURSOR_BYPASS))
      continue;

    svgaFirst = regs * 4;
    svgaLast = bytes;
    ring[FIFO_MIN] = ring[FIFO_NEXT] = ring[FIFO_STOP] = svgaFirst;
    ring[FIFO_MAX] = svgaLast;
    ring[FIFO_PITCH_LOCK] = 0;
    ring[FIFO_CURSOR_ON] = 0;
    if (regs > FIFO_CURSOR_SCREEN)
      ring[FIFO_CURSOR_SCREEN] = ~0u; // Coordinates are relative to the virtual desktop.
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    U enabled = svgaRead(SVGA_ENABLE) & 1;
    if (!enabled) {
      svgaWrite(SVGA_PITCH_LOCK, 0);
      svgaWrite(SVGA_BPP, 32);
      svgaWrite(SVGA_WIDTH, width);
      svgaWrite(SVGA_HEIGHT, height);
      svgaWrite(SVGA_ENABLE, 1);
    }
    if (svgaRead(SVGA_WIDTH) != width || svgaRead(SVGA_HEIGHT) != height ||
        svgaRead(SVGA_BPP) != 32 || svgaRead(SVGA_PITCH) != pitch * 4 ||
        svgaRead(SVGA_FB_OFFSET) || svgaRead(SVGA_GREEN) != 0xff00 ||
        svgaRead(SVGA_RED) != (swapRGB ? 0xff : 0xff0000) ||
        svgaRead(SVGA_BLUE) != (swapRGB ? 0xff0000 : 0xff)) {
      if (!enabled)
        svgaWrite(SVGA_ENABLE, 0);
      continue;
    }
    svgaWrite(SVGA_TRACES, 1);
    svgaWrite(SVGA_CONFIG, 1);
    svgaFifo = ring;
    U probe[] = {SVGA_UPDATE, 0, 0, 1, 1};
    if (svgaSubmit(probe, sizeof probe / sizeof *probe))
      for (U i = 0; i < 1000000; i++)
        if (ring[FIFO_STOP] == ring[FIFO_NEXT]) {
          svgaWrite(SVGA_TRACES, 0);
          svgaDamage = 1;
          return;
        }
    // An unresponsive FIFO must not make GOP output or the software cursor disappear.
    svgaWrite(SVGA_CONFIG, 0);
    if (!enabled)
      svgaWrite(SVGA_ENABLE, 0);
    svgaFifo = 0;
    return;
  }
}

static void svgaTraceFallback(void) {
  if (svgaDamage) {
    svgaWrite(SVGA_TRACES, 1);
    svgaDamage = 0;
    displayValid = 0;
  }
}

// Return false only on the handoff back to traced framebuffer writes.
static int svgaUpdate(int left, int top, int right, int bottom) {
  if (!svgaDamage)
    return 1;
  U cmd[] = {SVGA_UPDATE, left, top, right - left, bottom - top};
  if (svgaSubmit(cmd, sizeof cmd / sizeof *cmd))
    return 1;
  svgaTraceFallback();
  return 0;
}

static U pointerPixel(int i, int j, U light, U dark) {
  int edge = j * 2 / 3;
  if (i > edge || (j >= 15 && i >= 6))
    return 0;
  return 0xff000000u | (i && i < edge && j < 19 ? light : dark);
}

static int svgaPointer(int x, int y, int visible, U light, U dark) {
  static U oldLight, oldDark;
  static int oldX = -1, oldY = -1, oldVisible = -1;
  if (!svgaFifo || svgaCursorFailed)
    return 0;
  if (visible && (oldVisible < 0 || light != oldLight || dark != oldDark)) {
    U cmd[6 + POINTER_W * POINTER_H] = {SVGA_DEFINE_ALPHA, 0, 0, 0, POINTER_W,
                                       POINTER_H};
    for (int j = 0; j < POINTER_H; j++)
      for (int i = 0; i < POINTER_W; i++)
        cmd[6 + j * POINTER_W + i] = pointerPixel(i, j, light, dark);
    if (!svgaSubmit(cmd, sizeof cmd / sizeof *cmd)) {
      svgaFifo[FIFO_CURSOR_ON] = 0;
      __atomic_thread_fence(__ATOMIC_SEQ_CST);
      svgaFifo[FIFO_CURSOR_COUNT]++;
      svgaWrite(SVGA_SYNC, 1);
      svgaCursorFailed = 1;
      svgaTraceFallback();
      return 0;
    }
    oldLight = light;
    oldDark = dark;
  } else if (x == oldX && y == oldY && visible == oldVisible)
    return 1;
  oldX = x;
  oldY = y;
  oldVisible = visible;
  svgaFifo[FIFO_CURSOR_X] = x;
  svgaFifo[FIFO_CURSOR_Y] = y;
  svgaFifo[FIFO_CURSOR_ON] = visible;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  svgaFifo[FIFO_CURSOR_COUNT]++;
  svgaWrite(SVGA_SYNC, 1);
  return 1;
}
