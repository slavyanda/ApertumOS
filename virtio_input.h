// VirtIO 1.2, sections 2.7, 4.1 and 5.8. Modern PCI, split event queue.
// Target: QEMU x86-64, bus 0 function 0, firmware-assigned identity-mapped
// MMIO, coherent identity DMA, single CPU. No Boot Services or host agent.
typedef unsigned short Vi16;
typedef struct { Vi16 type, code; int value; } ViEvent;
typedef struct { L addr; U len; Vi16 flags, next; } ViDescriptor;
typedef struct { U id, length; } ViUsed;
enum { VI_COUNT = 64 };
typedef struct {
  ViDescriptor desc[VI_COUNT];
  Vi16 noInterrupt, available, slots[VI_COUNT];
  Vi16 flags, used;
  ViUsed complete[VI_COUNT];
  ViEvent event[VI_COUNT];
} ViQueue;
typedef struct {
  U deviceSelect, deviceFeatures, driverSelect, driverFeatures;
  Vi16 vector, queues;
  B status, generation;
  Vi16 select, size, irq, enable, offset;
  U desc[2], driver[2], device[2];
} ViCommon;
_Static_assert(sizeof(ViCommon)==56 && sizeof(ViDescriptor)==16 &&
               sizeof(ViEvent)==8, "virtio ABI");

typedef struct {
  volatile ViCommon *common;
  volatile B *config;
  volatile Vi16 *notify;
  U multiplier, notifyBytes;
} ViPci;
static volatile ViQueue viQueue __attribute__((aligned(4096)));
static ViPci vi;
static Vi16 viNext;
static int viMaxX, viMaxY, viButtons;
static PointerSample viPending;

static int viCapabilities(U dev, ViPci *bus) {
  U pos = pciRead(dev + 0x34) & 255;
  for (int i = 0; pos && i < 48; ++i) {
    if (pos < 0x40 || pos & 3) return 0;
    U cap = pciRead(dev + pos);
    U type = cap >> 24, size = (cap >> 16) & 255;
    if ((cap & 255) == 9 && (type == 1 || type == 2 || type == 4)) {
      if (size < (type == 2 ? 20 : 16) || pos + size > 256) return 0;
      U bar = pciRead(dev + pos + 4) & 255;
      if (bar > 5) return 0;
      U reg = dev + 16 + 4 * bar, low = pciRead(reg);
      if ((low & 3) || ((low & 4) && bar == 5)) return 0;
      L base = low & ~15u;
      if (low & 4) base |= (L)pciRead(reg + 4) << 32;
      U off = pciRead(dev + pos + 8), len = pciRead(dev + pos + 12);
      if (!base || base >= (1ULL << 47) || (off & 3) ||
          base + off + len >= (1ULL << 47)) return 0;
      L addr = base + off;
#ifdef APERTUM_VM
      if (!mapDevice(addr, len)) return 0;
#endif
      if (type == 1 && len >= sizeof(ViCommon)) bus->common = (volatile ViCommon *)addr;
      if (type == 4 && len >= 136) bus->config = (volatile B *)addr;
      if (type == 2 && len >= 2) {
        bus->notify = (volatile Vi16 *)addr;
        bus->multiplier = pciRead(dev + pos + 16);
        bus->notifyBytes = len;
      }
    }
    pos = (cap >> 8) & 255;
  }
  return !pos && bus->common && bus->config && bus->notify;
}

static int viAxis(volatile B *cfg, int axis) {
  cfg[0] = 0x12; // VIRTIO_INPUT_CFG_ABS_INFO
  cfg[1] = axis;
  volatile int *info = (volatile int *)(cfg + 8);
  return cfg[2] >= 20 && !info[0] && info[1] > 0 ? info[1] : 0;
}

static void viAddress(volatile U *reg, const volatile void *p) {
  reg[0] = (U)(L)p;
  reg[1] = (L)p >> 32;
}

static void viKick(void) {
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  *vi.notify = 0;
}

static void viInit(void) {
  for (U slot = 0; slot < 32; ++slot) {
    U dev = 0x80000000u | (slot << 11);
    if (pciRead(dev) != 0x10521af4) continue;
    ViPci bus = {0};
    if (!viCapabilities(dev, &bus)) continue;
    U command = pciRead(dev + 4);
    if (!(command & 2)) continue; // firmware must already have enabled memory decoding
    volatile B *cfg = bus.config;
    cfg[0] = 0x11; // VIRTIO_INPUT_CFG_EV_BITS, EV_KEY, BTN_LEFT
    cfg[1] = 1;
    if (cfg[2] <= 34 || !(cfg[8 + 34] & 1)) continue;
    viMaxX = viAxis(cfg, 0);
    viMaxY = viAxis(cfg, 1);
    if (!viMaxX || !viMaxY) continue; // leave keyboards and relative-only devices alone

    volatile ViCommon *c = bus.common;
    c->status = 0;
    for (U n = 0; n < 100000 && c->status; n++) {}
    if (c->status) continue;
    c->status = 1; // ACKNOWLEDGE
    c->status = 3; // DRIVER
    c->deviceSelect = 1;
    if (!(c->deviceFeatures & 1)) goto fail;
    c->driverSelect = 0;
    c->driverFeatures = 0;
    c->driverSelect = 1;
    c->driverFeatures = 1; // VERSION_1 only
    c->status = 11;
    if (c->status != 11 || !c->queues) goto fail;
    c->select = 0;
    if (c->size < VI_COUNT || c->enable) goto fail;
    c->size = VI_COUNT;
    L off = (L)c->offset * bus.multiplier;
    if ((off & 1) || off + 2 > bus.notifyBytes) goto fail;
    bus.notify += off / 2;
    viQueue.noInterrupt = 1;
    for (int i = 0; i < VI_COUNT; ++i) {
      viQueue.desc[i] = (ViDescriptor){(L)&viQueue.event[i], sizeof(ViEvent), 2, 0};
      viQueue.slots[i] = i;
    }
    viQueue.available = VI_COUNT;
    viAddress(c->desc, viQueue.desc);
    viAddress(c->driver, &viQueue.noInterrupt);
    viAddress(c->device, &viQueue.flags);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    c->enable = 1;
    out32(0xcf8, dev + 4);
    asm volatile("outw %%ax,%%dx" : : "a"(command | 0x404), "d"(0xcfc) : "memory");
    vi = bus;
    c->status = 15; // DRIVER_OK, all buffers published
    viKick();
    return;
fail:
    c->status = 128;
  }
}

// Deliver complete frames only. Button and axis state persist across SYN_REPORT.
// An isolated wheel or button event must not warp the cursor back from PS/2.
static int viEvent(ViEvent e, PointerSample *out) {
  if (e.type == 1 && (e.code == 0x110 || e.code == 0x111)) {
    int bit = 1 << (e.code - 0x110);
    if (e.value) viPending.buttons |= bit;
    else viPending.buttons &= ~bit;
  } else if (e.type == 3 && e.code <= 1) {
    int value = e.value < 0 ? 0 : e.value;
    if (e.code) viPending.y = pointerPixelAt(value,0,viMaxY,H);
    else viPending.x = pointerPixelAt(value,0,viMaxX,W);
    viPending.absolute = 1;
  } else if (e.type == 2 && e.code == 8) {
    viPending.wheel = clamp(viPending.wheel - clamp(e.value,-12,12),-12,12);
  } else if (!e.type && !e.code) {
    *out = viPending;
    if (!out->absolute) out->x = out->y = 0;
    viPending.absolute = viPending.wheel = 0;
    return 1;
  }
  return 0;
}

static int viPoll(PointerSample *out) {
  if (!vi.common) return 0;
  Vi16 pending = viQueue.used - viNext;
  if (pending > VI_COUNT || vi.common->status != 15) goto stop;
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  for (int i = 0; i < pending; i++) {
    ViUsed entry = viQueue.complete[viNext++ % VI_COUNT];
    if (entry.id >= VI_COUNT || entry.length != sizeof(ViEvent)) goto stop;
    ViEvent e = viQueue.event[entry.id];
    Vi16 head = viQueue.available;
    viQueue.slots[head % VI_COUNT] = entry.id;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    viQueue.available = head + 1;
    if (viEvent(e, out)) {
      viKick();
      return 1;
    }
  }
  if (pending) viKick();
  return 0;
stop:
  vi.common->status = 0;
  vi.common = 0;
  *out = (PointerSample){0};
  return 1; // release this device's buttons
}
