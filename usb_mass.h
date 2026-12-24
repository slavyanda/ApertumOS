// USB Mass Storage, SCSI transparent command set, Bulk-Only Transport (BOT).
// One LUN and a pair of dedicated bulk endpoints. Reuse the slot's DMA page
// in order for CBW, data and CSW. xRoute keeps HID completions intact.
static int massInterface(XDevice *d, const B *data, U length) {
  if (length < 9 || data[0] != 9 || data[1] != 2 || !data[4] || !data[5] ||
      (data[2] | ((U)data[3] << 8)) != length) return 0;
  U in = 0, out = 0, intf = 0;
  int active = 0;
  for (U offset = 9; offset < length;) {
    const B *p = data + offset;
    if (length-offset < 2 || p[0] < 2 || p[0] > length-offset) return 0;
    if (p[1] == 4) {
      if (in && out) break;
      in = out = 0;
      active = p[0] == 9 && !p[3] && p[4] >= 2 && p[5] == 8 && p[6] == 6 && p[7] == 0x50;
      if (active) intf = p[2];
    } else if (active && p[1] == 5 && p[0] >= 7 && (p[3] & 3) == 2) {
      U packet = p[4] | ((U)p[5] << 8), ep = p[2] & 15;
      if (!ep || (p[2] & 0x70) || d->speed == 2 ||
          (d->speed == 1 ? packet < 8 || packet > 64 || (packet & (packet-1)) :
           packet != (d->speed == 3 ? 512 : 1024))) return 0;
      if (p[2] & 128) {
        if (in) return 0;
        in = ep*2+1;
        d->packet = packet;
      } else {
        if (out) return 0;
        out = ep*2;
        d->outPacket = packet;
      }
    }
    offset += p[0];
  }
  if (!in || !out) return 0;
  d->kind = X_STORAGE;
  d->intf = intf;
  d->dci = in;
  d->outDci = out;
  return 1;
}

static int xBulk(XDevice *d, int input, U length) {
  if (!length || length > PAGE_BYTES || xh.fatal || d->failed) return 0;
  U ep = input ? d->dci : d->outDci;
  L address = xPush(input ? &d->interrupt : &d->bulkOut,
                    (L)d->data, length, (X_NORMAL << 10) | X_IOC | 4);
  xRingDoorbell(d->slot, ep);
  L start = ticks;
  for (U i=0; !xh.fatal && i<40000000 && ticks-start<500; ++i) {
    XTrb e;
    if (!xPop(&e)) {
      asm volatile("pause");
      continue;
    }
    if (((e.control >> 10) & 63) == X_TRANSFER && e.parameter == address &&
        (e.control >> 24) == d->slot && ((e.control >> 16) & 31) == ep) {
      if (e.status == (X_SUCCESS << 24)) return 1;
      break;
    }
    xRoute(e);
  }
  // Release via Disable Slot before the next request can reuse these pages.
  d->failed = 1;
  xh.changes = 1;
  xh.errors++;
  return 0;
}

static void massCBW(B *b, U tag, U opcode, U lba, U bytes, int input) {
  memset(b, 0, 31);
  memcpy(b, "USBC", 4);
  memcpy(b+4, &tag, 4);
  memcpy(b+8, &bytes, 4);
  b[12] = input ? 128 : 0;
  b[14] = opcode < 0x20 ? 6 : 10;
  b[15] = opcode;
  if (opcode == 0x12 || opcode == 3) b[19] = bytes;
  if (opcode == 0x28 || opcode == 0x2a) {
    b[17] = lba >> 24;
    b[18] = lba >> 16;
    b[19] = lba >> 8;
    b[20] = lba;
    b[22] = bytes >> 17;
    b[23] = bytes >> 9;
  }
}

// 1 = complete, 0 = command failure, -1 = no valid status wrapper.
static int massStatus(const B *b, U tag) {
  U actual, residue;
  memcpy(&actual, b+4, 4);
  memcpy(&residue, b+8, 4);
  if (memcmp(b, "USBS", 4) || actual != tag || b[12] > 1) return -1;
  return b[12] || residue ? 0 : 1;
}

static int massCommand(XDevice *d, U opcode, U lba, U bytes, B *data) {
  int input = opcode != 0x2a;
  if (bytes > PAGE_BYTES || d->failed || xh.fatal) return -1;
  // Do not touch the previous DMA page if a connection changed between polls.
  U state = xh.op[256 + 4*(d->port-1)];
  if ((state & 0x20003) != 3 || !xHubAttached(d)) return -1;
  massCBW(d->data, ++d->tag, opcode, lba, bytes, input);
  if (!xBulk(d, 0, 31)) return -1;
  if (bytes) {
    if (!input) memcpy(d->data, data, bytes);
    if (!xBulk(d, input, bytes)) return -1;
    if (input) memcpy(data, d->data, bytes);
  }
  if (!xBulk(d, 1, 13)) return -1;
  return massStatus(d->data, d->tag);
}

static int massIO(void *context, U op, L lba, U count, B *data) {
  XDevice *d = context;
  if (!d || d->host>=xCount || !d->slot || d->kind!=X_STORAGE) return 0;
  XController *saved=xActive;
  xActive=xHosts+d->host;
  int ok=xh.running && (op==BLOCK_FLUSH ? massCommand(d,0x35,0,0,0) :
                       massCommand(d,op==BLOCK_WRITE?0x2a:0x28,lba,count*512,data))==1;
  xActive=saved;
  return ok;
}

static U massBE(const B *b) {
  return ((U)b[0]<<24) | ((U)b[1]<<16) | ((U)b[2]<<8) | b[3];
}
static void massEndpoint(U *ep, U size, U type, XRing ring) {
  ep[1] = (size << 16) | (type << 3) | (3 << 1);
  ep[2] = (U)(L)ring.base | 1;
  ep[3] = 0;
  ep[4] = PAGE_BYTES;
}

static int massConfigure(XDevice *d) {
  U *slot = xContext(d, 1u | (1u << d->dci) | (1u << d->outDci));
  memcpy(slot, d->pages, 4*xh.stride);
  U high = d->dci > d->outDci ? d->dci : d->outDci;
  slot[0] = (slot[0] & 0x07ffffffu) | (high << 27);
  d->bulkOut = (XRing){(volatile XTrb *)(d->pages + 5*PAGE_BYTES), 0, 1};
  massEndpoint(slot + xh.stride*d->dci, d->packet, 6, d->interrupt);
  massEndpoint(slot + xh.stride*d->outDci, d->outPacket, 2, d->bulkOut);
  if (!xCommand(X_CONFIGURE, d->slot, (L)(d->pages+PAGE_BYTES), 0)) return 0;
  B reply[36];
  if (massCommand(d, 0x12, 0, 36, reply) != 1 || (reply[0] & 31)) return 0;
  for (U n=0; n<6; ++n) {
    int ready = massCommand(d, 0, 0, 0, 0);
    if (ready == 1) break;
    if (ready < 0 || n == 5 || massCommand(d, 3, 0, 18, reply) != 1) return 0;
    xDelay(5);
  }
  if (massCommand(d, 0x25, 0, 8, reply) != 1 || massBE(reply+4) != 512 ||
      massBE(reply) == ~0u) return 0;
  d->drive = driveAdd("USB", d, massIO, (L)massBE(reply)+1, PAGE_BYTES/512);
  return d->drive != 0;
}
