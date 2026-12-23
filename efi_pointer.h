// UEFI Simple and Absolute Pointer, x64. No protocol is used after exit.
typedef struct {
  int x, y, z;
  B left, right;
} PcPointerState;
typedef struct {
  L x, y, z;
  B left, right;
} PcPointerMode;
typedef struct {
  L minX, minY, minZ, maxX, maxY, maxZ;
  U attributes;
} AbsoluteMode;
typedef struct {
  L x, y, z;
  U buttons;
} AbsoluteState;
typedef struct {
  Fn reset, read;
  void *wait;
  void *mode;
} PcPointer;
typedef struct {
  PcPointer *device;
  int rx, ry, buttons;
} EfiSource;
#include "pointer_sample.h"

static U pcPointerGuid[] = {0x31878c87,0x11d50b75,0x90004f9a,0x4dc13f27};
static U absoluteGuid[] = {0x8d59d32b,0x4ae9c655,0x59f2159b,0x432a9904};

static PcPointer *efiFindPointer(Fn *bs, void *consoleHandle, int absolute) {
  U *guid = absolute ? absoluteGuid : pcPointerGuid;
  PcPointer *p = 0;
  if (consoleHandle && bs[19] && !bs[19](consoleHandle, guid, &p) && p && p->read)
    return p;
  if (bs[40] && !bs[40](guid, 0, &p) && p && p->read)
    return p;
  return 0;
}

static int pcPointerDelta(int d, L resolution, int *remainder) {
  d = clamp(d,-32768,32768);
  if (!resolution || resolution > 2048) return d;
  int divisor = (int)resolution, n = d * 8 + *remainder;
  *remainder = n % divisor;
  return n / divisor;
}

// Re-resolve the interface before polling. A missing/replaced source must
// release its buttons without clearing another device's drag.
static int efiReadPointer(EfiSource *src, PcPointer *p, int absolute,
                          int width, int height, PointerSample *out) {
  *out = (PointerSample){0};
  if (src->device != p) {
    int released = src->buttons;
    *src = (EfiSource){.device = p};
    if (released) return 1;
  }
  if (!p) return 0;
  if (absolute) {
    AbsoluteState state = {0};
    AbsoluteMode *m = p->mode;
    if (!m || m->maxX <= m->minX || m->maxY <= m->minY ||
        p->read(p, &state))
      return 0;
    out->absolute = 1;
    out->x = pointerPixelAt(state.x, m->minX, m->maxX, width);
    out->y = pointerPixelAt(state.y, m->minY, m->maxY, height);
    out->buttons = state.buttons & 3;
  } else {
    PcPointerState state = {0};
    if (p->read(p, &state)) return 0;
    PcPointerMode *m = p->mode;
    out->x = pcPointerDelta(state.x, m ? m->x : 0, &src->rx);
    out->y = pcPointerDelta(state.y, m ? m->y : 0, &src->ry);
    out->buttons = !!state.left | (!!state.right << 1);
    out->wheel = -clamp(state.z, -12, 12);
  }
  src->buttons = out->buttons;
  return 1;
}
