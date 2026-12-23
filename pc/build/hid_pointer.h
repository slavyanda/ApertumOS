// HID 1.11 short items. Accept one Mouse application, one input report,
// buttons 1/2, byte-aligned X/Y and optional relative vertical wheel.
// Fail closed on ambiguous layouts rather than guessing by packet length.
typedef struct {
  B bytes, id, x, y, width, wheel, buttons, absolute;
  U maxX, maxY;
} HidLayout;

static int hidLayout(HidLayout *layout, const B *data, U length) {
  HidLayout m = {0};
  U page = 0, size = 0, count = 0, depth = 0, bits = 0;
  U usages[8], used = 0, first = 0, last = 0, maximum = 0;
  int minimum = 0;
  for (U i = 0; i < length;) {
    B prefix = data[i++];
    U n = prefix & 3;
    if (n == 3) n = 4;
    if (prefix == 0xfe || n > length - i) return 0;
    U v = 0;
    for (U k = 0; k < n; k++) v |= (U)data[i++] << (8 * k);
    switch (prefix & 0xfc) {
    case 0x04: page = v; continue;
    case 0x14:
      minimum = n == 1 ? (signed char)v : n == 2 ? (short)v : (int)v;
      continue;
    case 0x24: maximum = v; continue;
    case 0x34: case 0x44: case 0x54: case 0x64: continue; // physical units
    case 0x74: size = v; continue;
    case 0x84:
      if (!v || v > 255 || bits) return 0;
      m.id = v;
      bits = 8;
      continue;
    case 0x94: count = v; continue;
    case 0x08:
      if (used == 8) return 0;
      usages[used++] = v;
      continue;
    case 0x18: first = v; continue;
    case 0x28: last = v; continue;
    case 0xa0:
      if (!depth && (v != 1 || page != 1 || used != 1 || usages[0] != 2)) return 0;
      if (++depth > 8) return 0;
      break;
    case 0xc0:
      if (!depth || (!--depth && i != length)) return 0;
      break;
    case 0x80:
      if (!depth || !size || size > 64 || !count || count > 64 ||
          bits + size * count > 64) return 0;
      if (!(v & 1)) {
        if (!(v & 2)) return 0; // arrays are not pointer axes
        if (page == 9) {
          if (m.buttons || size != 1 || count < 2 || first != 1 || last != count)
            return 0;
          m.buttons = bits + 1;
        } else {
          if (page != 1 || (bits & 7) || used != count) return 0;
          for (U k = 0; k < count; ++k) {
            U pos = (bits + k * size) / 8;
            if (usages[k] == 0x38) {
              if (size != 8 || !(v & 4) || minimum >= 0 || m.wheel) return 0;
              m.wheel = pos + 1;
              continue;
            }
            if ((size != 8 && size != 16) || (usages[k] != 0x30 && usages[k] != 0x31))
              return 0;
            int absolute = !(v & 4);
            if (m.width && (m.width != size || m.absolute != absolute)) return 0;
            if (absolute ? (minimum || !maximum || maximum >= (1u << size)) : minimum >= 0)
              return 0;
            m.width = size;
            m.absolute = absolute;
            if (usages[k] == 0x30) {
              if (m.x) return 0;
              m.x = pos + 1;
              m.maxX = maximum;
            } else {
              if (m.y) return 0;
              m.y = pos + 1;
              m.maxY = maximum;
            }
          }
        }
      }
      bits += size * count;
      break;
    default: return 0;
    }
    used = first = last = 0;
  }
  if (depth || !m.buttons || !m.x || !m.y) return 0;
  m.bytes = (bits + 7) / 8;
  *layout = m;
  return 1;
}

static int hidAxis(const B *r, int width, int absolute, U high, int pixels) {
  U v = width == 8 ? *r : r[0] | ((U)r[1] << 8);
  if (absolute) return pointerPixelAt(v, 0, high, pixels);
  return width == 8 ? (signed char)v : (short)v;
}

static int hidSample(const HidLayout *m, const B *r, L bytes, PointerSample *s) {
  if (bytes < m->bytes || (m->id && *r != m->id)) return 0;
  int bit = m->buttons - 1;
  s->buttons = ((r[bit / 8] >> (bit % 8)) & 1) |
               (((r[(bit + 1) / 8] >> ((bit + 1) % 8)) & 1) << 1);
  s->absolute = m->absolute;
  s->x = hidAxis(r + m->x - 1, m->width, m->absolute, m->maxX, W);
  s->y = hidAxis(r + m->y - 1, m->width, m->absolute, m->maxY, H);
  s->wheel = m->wheel ? -(signed char)r[m->wheel - 1] : 0;
  return 1;
}
