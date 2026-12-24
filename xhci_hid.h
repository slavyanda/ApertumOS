// Device enumeration on the root controller and downstream hubs. All DMA buffers are in the same
// six-page allocation. Free only once Disable Slot has completed.

static int xInterface(XDevice *d, const B *data, U length, U *reportBytes) {
  if (length < 9 || data[0] != 9 || data[1] != 2 || !data[4] || !data[5] ||
      (data[2] | ((U)data[3] << 8)) != length) return 0;
  U kind = 0, report = 0, intf = 0;
  for (U offset = 9; offset < length;) {
    const B *p = data + offset;
    if (length - offset < 2 || p[0] < 2 || p[0] > length - offset) return 0;
    if (p[1] == 4) {
      kind = report = 0;
      if (p[0]==9 && p[5]==9 && !p[3] && !p[6] && p[7]<=2) {
        kind=X_HUB;
        intf=p[2];
      } else if (p[0] == 9 && p[5] == 3 && !p[3]) {
        intf = p[2];
        if (p[6] == 1 && (p[7] == 1 || p[7] == 2)) kind = p[7];
        else if (!p[6] && !p[7]) kind = 3; // must verify Mouse usage later
      }
    } else if (p[1] == 0x21 && p[0] == 9 && p[5] == 1 && p[6] == 0x22) {
      report = p[7] | (p[8] << 8);
    } else if (kind && p[1] == 5 && p[0] >= 7 && (p[3] & 3) == 3 &&
               p[2] >= 0x81 && p[2] <= 0x8f && p[6]) {
      U packet = p[4] | (p[5] << 8);
      if (packet < (kind==X_HUB ? 1 : kind==X_KEYBOARD ? 8 : 3) || packet > 64) return 0;
      if (d->speed >= 3 && p[6] > 16) return 0;
      d->kind = kind;
      d->intf = intf;
      d->packet = packet;
      d->dci = (p[2] & 15) * 2 + 1;
      // Period in 125 us units encoded as log2. Round FS/LS down.
      d->interval = d->speed >= 3 ? p[6] - 1 : 3;
      if (d->speed < 3)
        for (U period = p[6]; period > 1; period >>= 1) d->interval++;
      *reportBytes = report;
      return 1;
    }
    offset += p[0];
  }
  return 0;
}

static U *xContext(XDevice *d, U add) {
  U *input = (U *)(d->pages + PAGE_BYTES);
  memset(input, 0, PAGE_BYTES);
  input[1] = add;
  return input + xh.stride;
}

static void xEndpoint(U *ep, U size, U interval, L ring, int control) {
  ep[0] = interval << 16;
  ep[1] = (size << 16) | ((control ? 4u : 7u) << 3) | (3 << 1);
  ep[2] = (U)ring | 1;
  ep[3] = ring >> 32;
  ep[4] = control ? 8 : size | (size << 16);
}

#include "usb_hub.h"
#include "usb_mass.h"

static int xEnumerate(XDevice *d) {
  d->host=(U)(xActive-xHosts);
  if (!xCommand(X_ENABLE, 0, 0, &d->slot)) return 0;
  if (!d->slot || d->slot > xh.slots || xh.dcbaa[d->slot]) {
    xh.fatal = 1;
    return 0;
  }
  d->pages = newPages(X_SLOT_PAGES, 1, DMA_TOP);
  if (!d->pages) return 0;
  xh.dcbaa[d->slot] = (L)d->pages;
  L input = (L)(d->pages + PAGE_BYTES);
  d->control = (XRing){(volatile XTrb *)(d->pages + 2*PAGE_BYTES), 0, 1};
  d->interrupt = (XRing){(volatile XTrb *)(d->pages + 3*PAGE_BYTES), 0, 1};
  d->data = d->pages + 4*PAGE_BYTES;
  U *slot = xContext(d, 3);
  slot[0] = d->route | (d->speed << 20) | (1 << 27);
  slot[1] = d->port << 16;
  slot[2] = d->tt;
  U mps = d->speed >= 4 ? 512 : d->speed == 3 ? 64 : 8;
  xEndpoint(slot + xh.stride, mps, 0, (L)d->control.base, 1);
  if (!xCommand(X_ADDRESS, d->slot, input, 0)) return 0;
  xDelay(1);
  B *buf = d->data;
  if (!xControl(d, 0x80, 6, 0x100, 0, 8) || buf[0] != 18 || buf[1] != 1)
    return 0;
  if (d->speed == 1 && buf[7] != mps) {
    if (buf[7] != 16 && buf[7] != 32 && buf[7] != 64) return 0;
    U *ep = xContext(d, 2) + xh.stride;
    memcpy(ep, d->pages + 4*xh.stride, 4*xh.stride);
    ep[1] = (ep[1] & 65535) | ((U)buf[7] << 16);
    if (!xCommand(X_EVALUATE, d->slot, input, 0)) return 0;
  }
  if (!xControl(d, 0x80, 6, 0x200, 0, 9)) return 0;
  U length = buf[2] | (buf[3] << 8), report = 0;
  if (length < 9 || length > PAGE_BYTES || !xControl(d, 0x80, 6, 0x200, 0, length) ||
      (!xInterface(d, buf, length, &report) && !massInterface(d, buf, length))) return 0;
  U configuration = buf[5];
  if (!xControl(d, 0, 9, configuration, 0, 0)) return 0; // SET_CONFIGURATION
  if (d->kind == X_STORAGE) return massConfigure(d);
  U think=0;
  if (d->kind==X_HUB) {
    if (!xHubDescribe(d,&think)) return 0;
  } else if (d->kind == X_KEYBOARD) {
    if (!xControl(d, 0x21, 11, 0, d->intf, 0)) return 0; // SET_PROTOCOL(Boot)
  } else {
    if (!report || report > 512 || !xControl(d, 0x81, 6, 0x2200, d->intf, report) ||
        !hidLayout(&d->layout, buf, report) || d->layout.bytes > d->packet) {
      if (d->kind != X_POINTER || !xControl(d, 0x21, 11, 0, d->intf, 0)) return 0;
      d->layout = (HidLayout){.bytes=3,.buttons=1,.x=2,.y=3,.width=8};
    }
    d->kind = X_POINTER;
  }
  slot = xContext(d, 1u | (1u << d->dci));
  memcpy(slot, d->pages, 4*xh.stride);
  slot[0] = (slot[0] & 0x07ffffffu) | (d->dci << 27);
  if (d->kind==X_HUB) {
    slot[0]|=1u<<26;
    slot[1]=(slot[1]&0xffffffu)|(d->ports<<24);
    slot[2]=(slot[2]&~(3u<<16))|(think<<16);
  }
  xEndpoint(slot + xh.stride*d->dci, d->packet, d->interval, (L)d->interrupt.base, 0);
  return xCommand(X_CONFIGURE, d->slot, input, 0);
}

static void xListen(XDevice *d) {
  d->received = 0;
  B *dma=d->kind==X_HUB?d->pages+5*PAGE_BYTES:d->data;
  d->queued = xPush(&d->interrupt, (L)dma, d->packet,
                    (X_NORMAL << 10) | X_IOC | 4); // interrupt on short packet
  xRingDoorbell(d->slot, d->dci);
}

static int xScan(B usage) {
  static const B alpha[] = {30,48,46,32,18,33,34,35,23,36,37,38,50,
                            49,24,25,16,19,31,20,22,47,17,45,21,44};
  static const B other[] = {28,1,14,15,57,12,13,26,27,43,43,39,40,41,51,52,53,58};
  static const B nav[] = {82,71,73,83,79,81,77,75,80,72};
  if (usage >= 4 && usage < 30) return alpha[usage-4];
  if (usage >= 30 && usage < 40) return usage-28;
  if (usage >= 40 && usage < 58) return other[usage-40];
  if (usage >= 58 && usage < 68) return usage+1;
  if (usage == 68 || usage == 69) return usage+19;
  if (usage >= 73 && usage <= 82) return nav[usage-73];
  if (usage == 88) return 28;
  return 0;
}

static int xKeyIn(const B *report, U end, B usage) {
  for (U i = 2; i < end; i++) if (report[i] == usage) return 1;
  return 0;
}

// Standalone Win and Alt+Tab act on release, as does an otherwise unused Alt+Shift chord.
// Both can change the desktop without a printable key in the report.
static int xKeyboard(XDevice *d, const B *report) {
  int redraw=0;
  static const B modifiers[] = {29,42,56,91};
  for (int i = 2; i < 8; ++i)
    if (report[i] && report[i] <= 3) return 0; // rollover: retain state
  B *old = d->keys;
  if (!memcmp(old, report, 8)) return 0;
  for (U i = 2; i < 8; i++) {
    int code = xScan(old[i]);
    if (code && !xKeyIn(report, 8, old[i]) && !xKeyIn(old, i, old[i])) key(code | 128);
  }
  // Release first so an Alt-to-Shift transition is not a layout chord.
  for (int down=0; down<=1; down++) {
    for (int i=0; i<4; i++) {
      int mask=0x11<<i;
      if (!!(old[0]&mask)!=down && !!(report[0]&mask)==down)
        key(modifiers[i] | (down ? 0 : 128));
    }
  }
  if (((old[0]&0x44) && !(report[0]&0x44)) ||
      ((old[0]&0x88) && !(report[0]&0x88)) ||
      ((old[0]&0x22) && (old[0]&0x44) && !(report[0]&0x22))) redraw=1;
  for (U i = 2; i < 8; ++i) {
    int code = xScan(report[i]);
    if (code && !xKeyIn(old, 8, report[i]) && !xKeyIn(report, i, report[i])) {
      key(code);
      redraw=1;
    }
  }
  memcpy(old, report, 8);
  return redraw;
}

static int xButtons(void) {
  int buttons = 0;
  for (U host=0;host<xCount;host++)
    for (U i=0;i<X_SLOTS;i++) buttons|=xHosts[host].dev[i].pressed;
  return buttons;
}

static void xRelease(XDevice *d) {
  // Tear down children before disabling their upstream slot. A controller
  // with an uncertain completion keeps its DMA pages quarantined.
  if (d->slot && d->kind==X_HUB)
    for (U i=0;i<X_SLOTS;i++) {
      XDevice *child=xh.dev+i;
      if (child->parent==d->slot && child->depth==d->depth+1) xRelease(child);
    }
  if (d->kind == X_KEYBOARD) {
#ifdef APERTUM_DESKTOP
    if (d->keys[0]&0x88) keyboard.winTap=0;
#endif
    xKeyboard(d, (B[8]){0});
  }
  d->queued = 0;
  driveRemove(d->drive);
  d->pressed = 0;
  if (d->slot && !xh.fatal) {
    if (!xCommand(X_DISABLE, d->slot, 0, 0)) xh.fatal = 1;
    else {
      xh.dcbaa[d->slot] = 0;
      if (d->pages) dropPages(d->pages);
    }
  }
  memset(d, 0, sizeof *d);
}

static XDevice *xUnused(void) {
  for (U i=0;i<X_SLOTS;i++) if (!xh.dev[i].port) return xh.dev+i;
  return 0;
}
static void xConnect(XDevice *d) {
  if (xEnumerate(d)) {
    if (d->kind!=X_STORAGE && d->kind!=X_HUB) xListen(d);
  } else {
    // Unsupported devices occupy a port, but not a hardware slot.
    XDevice marker={.host=d->host,.port=d->port,.parent=d->parent,
                    .child=d->child,.depth=d->depth};
    xRelease(d);
    *d=marker;
  }
}
static void xScanHub(XDevice *hub) {
  hub->pending=0;
  for (U port=1;port<=hub->ports && !xh.fatal;port++) {
    U status;
    if (!xHubStatus(hub,port,&status) || !xHubAck(hub,port,status)) {
      hub->failed=xh.changes=1;
      xh.errors++;
      return;
    }
    XDevice *d=0;
    for (U i=0;i<X_SLOTS;i++)
      if (xh.dev[i].parent==hub->slot && xh.dev[i].child==port) d=xh.dev+i;
    if (d && (status&3)==3 && !(status&0x1001c) && !d->failed) continue;
    if (d) xRelease(d);
    if (xh.fatal || !(status&1) || (status&8)) continue;
    U speed;
    d=xUnused();
    if (d && xHubReset(hub,port,&speed) && xHubPath(d,hub,port,speed)) xConnect(d);
  }
  if (!xh.fatal && !hub->queued) xListen(hub);
}

static void xPorts(void) {
  xh.changes = 0;
  for (U port = 1; port <= xh.ports && !xh.fatal; ++port) {
    volatile U *reg = xh.op + 256 + 4*(port-1);
    U state = *reg;
    XDevice *d = 0;
    for (U i = 0; i < X_SLOTS; i++)
      if (xh.dev[i].port == port && !xh.dev[i].parent) d = xh.dev + i;
    if (d && (state & 1) && !(state & (1 << 17)) && !d->failed) continue;
    if (d) xRelease(d);
    if (xh.fatal) return;
    // Write only power and RW1C change bits. Never echo Port Enabled.
    if (state & 0xfe0000) *reg = (state & 0xfe0000) | 512;
    if (!(state & 1)) continue;
    d=xUnused();
    if (!d) continue;
    if (!(state & 2) || ((state >> 10) & 15) < 4) {
      *reg = 512 | 16;
      if (!xWait(reg, 19, 3)) continue;
      xDelay(2);
      state = *reg;
      *reg = (state & 0xfc0000) | 512;
    }
    d->speed = (state >> 10) & 15;
    d->port = port;
    xConnect(d);
  }
  // Breadth first, even if a hotplug operation reused an earlier array slot.
  for (U depth=0;depth<X_DEPTH && !xh.fatal;depth++)
    for (U i=0;i<X_SLOTS && !xh.fatal;i++) {
      XDevice *hub=xh.dev+i;
      if (hub->kind==X_HUB && hub->depth==depth && hub->pending && !hub->failed)
        xScanHub(hub);
    }
}

// Return true for a keyboard action, drag, button transition or wheel.
// Motion alone uses the desktop's inexpensive cursor path.
static int xPollOne(int otherButtons) {
  if (!xh.running) return 0;
  int action = 0;
  xCollectOne();
  if (xh.op[1] & 0x1004) xh.fatal = 1;
  if (!xh.fatal && (xh.changes || ticks - xh.scanned >= 25)) {
    xh.scanned = ticks;
    xPorts();
  }
  if (xh.fatal) {
    xh.op[0] = 0;
    xh.running = 0;
    xh.errors++;
    for (U i = 0; i < X_SLOTS; i++) xRelease(xh.dev + i);
  }
  int state = otherButtons | xButtons();
  if (state != held) { mouse(0,0,state); action = 1; }
  for (U i = 0; i < X_SLOTS; ++i) {
    XDevice *d = xh.dev+i;
    if (!d->slot) continue;
    if (d->failed) {
      XDevice *parent=xHubParent(d);
      if (parent) parent->pending=1;
      xh.changes=1;
      xh.errors++;
      continue;
    }
    if (d->kind==X_HUB || d->kind==X_STORAGE) continue;
    if (d->kind == X_KEYBOARD) {
      for (U j=0; d->keyCount && j<X_KEYS && !xh.fatal; j++) {
        B report[8];
        memcpy(report, d->reports[d->readKey], 8);
        d->readKey = (d->readKey + 1) % X_KEYS;
        --d->keyCount;
        action |= xKeyboard(d, report);
      }
      if (d->queued || xh.fatal || d->failed) continue;
    } else {
      if (d->queued) continue;
      PointerSample s;
      if (hidSample(&d->layout, d->data, d->received, &s)) {
        d->pressed = s.buttons;
        state = otherButtons | xButtons();
        action |= state || state != held;
        if (s.absolute) pointerAt(s.x,s.y,state);
        else mouse(s.x,s.y,state);
        action |= pointerScroll(s.wheel);
      }
    }
    xListen(d);
  }
  return action;
}

static void xDiscoverAll(void) {
  for (U host=0;host<xCount;host++) {
    xActive=xHosts+host;
    if (xh.running) xPorts();
  }
  xActive=xHosts;
}
static int xPoll(int otherButtons) {
  int action=0;
  for (U host=0;host<xCount;host++) {
    xActive=xHosts+host;
    action|=xPollOne(otherButtons);
  }
  xActive=xHosts;
  return action;
}
