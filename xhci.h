#include "pci_bus.h"
// xHCI 1.x, PCI/MMIO, root ports and USB 1.x/2.0 hubs. Polling, one command and one
// control request at a time. The sole consumer of the event ring also routes
// interrupt completions while an unrelated device is being enumerated.
#include "hid_pointer.h"
enum {
  X_KEYBOARD = 1, X_POINTER = 2, X_STORAGE = 4, X_HUB = 5,
  X_KEYS = 32, X_HOSTS = 4, X_SLOTS = 16, X_TRBS = 256, X_SLOT_PAGES = 6, X_SCRATCH = 64,
  X_NORMAL = 1, X_SETUP = 2, X_DATA = 3, X_STATUS = 4, X_LINK = 6,
  X_ENABLE = 9, X_DISABLE = 10, X_ADDRESS = 11, X_CONFIGURE = 12,
  X_EVALUATE = 13, X_TRANSFER = 32, X_COMPLETE = 33, X_PORT = 34,
  X_SUCCESS = 1, X_SHORT = 13, X_IOC = 1 << 5, X_IN = 1 << 16
};
typedef struct { L parameter; U status, control; } XTrb;
typedef struct { volatile XTrb *base; U index, cycle; } XRing;
_Static_assert(sizeof(XTrb) * X_TRBS == PAGE_BYTES, "single segment ring");

typedef struct {
  U host, port, slot, speed, dci, packet, interval, intf, kind;
  U parent, child, route, depth, tt, ports, pending;
  B *pages, *data;
  XRing control, interrupt, bulkOut;
  U outDci, outPacket, tag;
  Drive *drive;
  L queued;
  U received;
  int failed, pressed;
  HidLayout layout;
  B keys[8], reports[X_KEYS][8];
  U readKey, keyCount;
} XDevice;

typedef struct {
  volatile U *op, *runtime, *doorbell;
  volatile L *dcbaa;
  XRing commands, events;
  U ports, slots, stride, changes, errors, completions;
  L scanned;
  int running, fatal;
  XDevice dev[X_SLOTS];
} XController;
// Only the boot CPU polls USB. Each synchronous dispatch saves the selected
// controller so a keyboard command can perform I/O on a different bus.
static XController xHosts[X_HOSTS], *xActive=xHosts;
static U xCount;
#define xh (*xActive)

static void xWrite64(volatile U *reg, L value) {
  reg[0] = (U)value;
  reg[1] = (U)(value >> 32);
}

static int xWait(volatile U *reg, U mask, U wanted) {
  L start = ticks;
  for (U i = 0; i < 2000000 && ticks - start < 100; ++i) {
    if ((*reg & mask) == wanted) return 1;
    asm volatile("pause");
  }
  return 0;
}

static void xDelay(U duration) {
  L start = ticks;
  for (U i = 0; i < 2000000 && ticks - start < duration; ++i)
    asm volatile("pause");
}

static void xStore(volatile XTrb *trb, L value, U status, U control) {
  trb->parameter = value;
  trb->status = status;
  __atomic_thread_fence(__ATOMIC_RELEASE);
  trb->control = control;
}

static L xPush(XRing *ring, L value, U status, U control) {
  volatile XTrb *t = ring->base + ring->index++;
  xStore(t, value, status, control | ring->cycle);
  if (ring->index == X_TRBS - 1) {
    xStore(t + 1, (L)ring->base, 0, (X_LINK << 10) | 2 | ring->cycle);
    ring->index = 0;
    ring->cycle ^= 1;
  }
  return (L)t;
}

static void xRingDoorbell(U slot, U endpoint) {
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  xh.doorbell[slot] = endpoint;
}

static int xPop(XTrb *out) {
  XRing *r = &xh.events;
  volatile XTrb *t = r->base + r->index;
  U flags = t->control;
  if ((flags & 1) != r->cycle) return 0;
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  *out = (XTrb){t->parameter, t->status, flags};
  if (++r->index == X_TRBS) {
    r->index = 0;
    r->cycle ^= 1;
  }
  xWrite64(xh.runtime + 6, (L)(r->base + r->index) | 8); // ERDP, clear EHB
  return 1;
}

static void xListen(XDevice *d);
static void xRoute(XTrb e) {
  U type = (e.control >> 10) & 63;
  if (type == X_PORT) {
    xh.changes = 1;
    return;
  }
  if (type == 37) xh.fatal = 1; // host controller event
  if (type != X_TRANSFER) return;
  for (U i = 0; i < X_SLOTS; ++i) {
    XDevice *d = xh.dev + i;
    if (!d->queued || d->queued != e.parameter || (e.control >> 24) != d->slot ||
        ((e.control >> 16) & 31) != d->dci) continue;
    U code = e.status >> 24, residual = e.status & 0xffffff;
    d->queued = 0;
    if ((code != X_SUCCESS && code != X_SHORT) || residual > d->packet)
      d->failed = 1;
    else {
      d->received = d->packet - residual;
      xh.completions++;
      if (d->kind==X_HUB) {
        d->pending=xh.changes=1;
        return;
      }
      // BOT may be waiting for several transfers while the shell is busy.
      // Keep listening without dispatching a key recursively into the shell.
      if (d->kind == X_KEYBOARD) {
        if (d->received >= 8 && d->keyCount < X_KEYS) {
          memcpy(d->reports[(d->readKey + d->keyCount) % X_KEYS], d->data, 8);
          d->keyCount++;
        }
        if (d->keyCount < X_KEYS && !xh.fatal) xListen(d);
      }
    }
    return;
  }
}

// Only use in the main loop, outside synchronous command/transfer waits.
// Drain completions and rearm HID input without dispatching callbacks.
// This keeps a slow redraw from stretching a key release over the next press.
static void xCollectOne(void) {
  if (!xh.running || xh.fatal) return;
  XTrb e;
  for (U n=0;n<X_TRBS && xPop(&e);n++) xRoute(e);
}

static void xCollect(void) {
  XController *saved=xActive;
  for (U host=0;host<xCount;host++) {
    xActive=xHosts+host;
    xCollectOne();
  }
  xActive=saved;
}

// Completion pointers are physical TRB addresses, not just endpoint IDs.
// Never recycle a slot's DMA memory after a lost command completion.
static int xAwait(L address, U type, U *slot) {
  L start = ticks;
  for (U i = 0; !xh.fatal && i < 5000000 && ticks - start < 100; ++i) {
    XTrb e;
    if (!xPop(&e)) {
      asm volatile("pause");
      continue;
    }
    U kind = (e.control >> 10) & 63;
    if (kind == type && e.parameter == address) {
      if (slot) *slot = e.control >> 24;
      return (e.status >> 24) == X_SUCCESS;
    }
    if (type == X_TRANSFER && kind == X_TRANSFER &&
        ((e.control >> 16) & 31) == 1 && (e.status >> 24) != X_SHORT)
      return 0; // control endpoint stalled before its status TRB
    xRoute(e);
  }
  xh.fatal = 1;
  return 0;
}

static int xCommand(U type, U slot, L input, U *result) {
  if (xh.fatal) return 0;
  L req = xPush(&xh.commands, input, 0, (type << 10) | (slot << 24));
  xRingDoorbell(0, 0);
  return xAwait(req, X_COMPLETE, result);
}

// Default control pipe supports descriptor reads and no-data class requests.
static int xControl(XDevice *d, U recipient, U request, U value, U index, U length) {
  if (length > PAGE_BYTES || xh.fatal) return 0;
  L setup = recipient | (request << 8) | ((L)value << 16) |
            ((L)index << 32) | ((L)length << 48);
  xPush(&d->control, setup, 8, (X_SETUP << 10) | 64 | (length ? 3 << 16 : 0));
  if (length) {
    memset(d->data, 0, length);
    xPush(&d->control, (L)d->data, length, (X_DATA << 10) | X_IN);
  }
  L status = xPush(&d->control, 0, 0, (X_STATUS << 10) | X_IOC | (length ? 0 : X_IN));
  xRingDoorbell(d->slot, 1);
  return xAwait(status, X_TRANSFER, 0);
}

static int xStart(U pci, L bar) {
  // Bound extended capability traversal and all operational register windows.
  if (!mapDevice(bar, 65536)) return 0;
  volatile U *cap = (volatile U *)bar;
  U version = cap[0] >> 16, op = cap[0] & 255, hcs = cap[1], hcc = cap[4];
  U db = cap[5] & ~3u, rt = cap[6] & ~31u;
  if (version < 0x100 || version >= 0x200 || op < 0x20 || op % 4 ||
      !db || db > 65536 - 4 * (X_SLOTS + 1) || !rt || rt > 65536 - 64)
    return 0;
  xh.stride = hcc & 4 ? 16 : 8; // 64 or 32 byte contexts in dwords
  xh.slots = (hcs & 255) < X_SLOTS ? hcs & 255 : X_SLOTS;
  xh.ports = hcs >> 24;
  if (!xh.slots || !xh.ports) return 0;
  U scratch = ((cap[2] >> 27) & 31) | ((cap[2] >> 16) & 0x3e0);
  if (scratch > X_SCRATCH) return 0;
  for (U pos = hcc >> 16, n = 0; pos && n < 128; n++) {
    if (pos >= 16383) return 0;
    U ext = cap[pos];
    if ((ext & 255) == 1) {
      cap[pos] = ext | (1 << 24); // OS-owned semaphore
      if (!xWait(cap + pos, 1 << 16, 0)) return 0;
      cap[pos+1] = 0; // mask legacy USB SMIs
      break;
    }
    U next = (ext >> 8) & 255;
    if (!next) break;
    if (n == 127) return 0;
    pos += next;
  }
  volatile U *regs = xh.op = cap + op / 4;
  xh.runtime = cap + rt / 4 + 8;
  xh.doorbell = cap + db / 4;
  if (!xWait(regs + 1, 1 << 11, 0)) return 0; // CNR
  regs[0] = 0;
  if (!xWait(regs + 1, 1, 1)) return 0;
  regs[0] = 2;
  if (!xWait(regs, 2, 0) || !xWait(regs + 1, 1 << 11, 0) || !(regs[2] & 1))
    return 0;

  // Permanent, below 4 GiB even on 64-bit controllers. Each ring fits a page.
  B *pool = newPages(4 + scratch, 1, DMA_TOP);
  if (!pool) return 0;
  xh.dcbaa = (volatile L *)pool;
  if (scratch) {
    L *pointers = (L *)(pool + 512);
    for (U i = 0; i < scratch; ++i) pointers[i] = (L)(pool + (4+i)*PAGE_BYTES);
    xh.dcbaa[0] = (L)pointers;
  }
  xh.commands = (XRing){(volatile XTrb *)(pool + PAGE_BYTES), 0, 1};
  xh.events = (XRing){(volatile XTrb *)(pool + 2 * PAGE_BYTES), 0, 1};
  XTrb *erst = (XTrb *)(pool + 3 * PAGE_BYTES);
  *erst = (XTrb){(L)xh.events.base, X_TRBS, 0};
  U cmd = pciRead(pci + 4);
  asm volatile("outw %%ax,%%dx" :: "a"(cmd | 0x406), "d"(0xcfc) : "memory");
  regs[14] = xh.slots;
  xWrite64(regs + 12, (L)xh.dcbaa);
  xWrite64(regs + 6, (L)xh.commands.base | 1);
  xh.runtime[2] = 1; // ERSTSZ
  xWrite64(xh.runtime + 6, (L)xh.events.base);
  xWrite64(xh.runtime + 4, (L)erst);
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  regs[0] = 1;
  if (!xWait(regs + 1, 1, 0)) {
    regs[0] = 0;
    return 0;
  }
  if (hcc & 8) { // port power control
    for (U i = 0; i < xh.ports; ++i) {
      volatile U *port = regs + 256 + 4*i;
      if (!(*port & 512)) *port = 512;
    }
  }
  return 1;
}

static void xInit(void) {
  for (U ordinal=0,dev;(dev=pciDevice(ordinal))!=0;ordinal++) {
    if ((pciRead(dev + 8) >> 8) != 0x0c0330 || !(pciRead(dev + 4) & 2)) continue;
    U low = pciRead(dev + 16);
    if (low & 3) continue;
    L bar = low & ~15u;
    if (low & 4) bar |= (L)pciRead(dev + 20) << 32;
    if (!bar) continue;
    if (xCount==X_HOSTS) break;
    xActive=xHosts+xCount++;
    if (xStart(dev, bar)) xh.running = xh.changes = 1;
    else xh.errors++;
  }
  xActive=xHosts;
}
