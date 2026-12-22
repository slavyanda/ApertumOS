// ApertumOS native framebuffer driver for QEMU Standard VGA, PCI 1234:1111.
// QEMU register layout: https://www.qemu.org/docs/master/specs/standard-vga.html
// BAR0 is the visible, little-endian XRGB8888 linear framebuffer.  BAR2 contains
// a flat 16-bit Bochs DISPI register file at +0x500. No writes to PCI config,
// legacy VGA I/O, unrelated display adapters or firmware after ExitBootServices.
enum {
  DISPI_ID = 0, DISPI_X = 1, DISPI_Y = 2, DISPI_BPP = 3, DISPI_ENABLE = 4,
  DISPI_STRIDE = 6, DISPI_ROWS = 7, DISPI_LEFT = 8, DISPI_TOP = 9,
  DISPI_MEMORY = 10,
  DISPI_ON = 1, DISPI_CAPS = 2, DISPI_LINEAR = 64, DISPI_KEEP = 128
};
static volatile unsigned short *dispi;
static U *vgaBase;
static int vgaActive, vgaBootW, vgaBootH;
static U vgaMemoryKiB;

static int vgaFits(int w, int h) {
  if (w < 1024 || w > MAX_WIDTH || h < 720 || h > MAX_HEIGHT || (w & 7))
    return 0;
  L bytes = (L)w * h * sizeof(U);
  return bytes <= surfaceCapacity && bytes <= (L)vgaMemoryKiB * 1024;
}

// Keep the EDID/GOP-selected boot geometry reachable even if it is not one
// of the presets. Avoid all register writes on unrecognised or oversized modes.
static int vgaAvailable(int w, int h) {
  if (!vgaActive || !vgaFits(w,h)) return 0;
  return (w == vgaBootW && h == vgaBootH) || (w == 1024 && h == 768) ||
         (w == 1280 && (h == 720 || h == 800)) ||
         (w == 1600 && h == 900) || (w == 1920 && h == 1080);
}

static int vgaMatches(U w, U h, U stride) {
  U control = dispi[DISPI_ENABLE];
  return (control & (DISPI_ON | DISPI_CAPS | DISPI_LINEAR)) == (DISPI_ON | DISPI_LINEAR)
      && dispi[DISPI_X] == w && dispi[DISPI_Y] == h && dispi[DISPI_BPP] == 32
      && dispi[DISPI_STRIDE] == stride && dispi[DISPI_ROWS] >= h
      && !dispi[DISPI_LEFT] && !dispi[DISPI_TOP];
}

static void vgaProgram(U w, U h, U stride, U flags) {
  dispi[DISPI_ENABLE] = 0;
  dispi[DISPI_X] = w;
  dispi[DISPI_Y] = h;
  dispi[DISPI_BPP] = 32;
  // Enabling DISPI can reset the virtual stride. Set it after enabling.
  dispi[DISPI_ENABLE] = flags | DISPI_KEEP;
  dispi[DISPI_STRIDE] = stride;
  dispi[DISPI_LEFT] = 0;
  dispi[DISPI_TOP] = 0;
  if (!(flags & DISPI_KEEP)) dispi[DISPI_ENABLE] = flags;
}

// Only publish the new layout after readback. The caller relays out windows,
// rebuilds the wallpaper and paints a complete frame before resuming input.
static int vgaSwitch(int w, int h) {
  if (!vgaMatches(W,H,pitch)) return 0;
  U flags = dispi[DISPI_ENABLE];
  vgaProgram(w,h,w,DISPI_ON | DISPI_LINEAR | DISPI_KEEP);
  if (!vgaMatches(w,h,w)) {
    vgaProgram(W,H,pitch,flags);
    presentValid = 0;
    return 0;
  }
  video = vgaBase;
  pitch = w;
  swapRGB = 0;
  displayLayout(w,h);
  return 1;
}

static int vgaMode(int w, int h) {
  return vgaAvailable(w,h) && vgaSwitch(w,h);
}

static void videoTakeover(void) {
  if (safeBoot || vgaActive || swapRGB || !video || !surfacePool) return;
  // Only accept the primary bus-0 VGA function backing this GOP framebuffer.
  // This rejects a secondary card, an I/O BAR, a 64-bit BAR and stale mappings.
  U address = 0, mmio = 0;
  for (U dev = 0x80000000u; dev < 0x80010000u; dev += 0x800) {
    if (pciRead(dev) != 0x11111234 || (pciRead(dev+8) >> 8) != 0x030000 ||
        !(pciRead(dev+4) & 2)) continue;
    U fb = pciRead(dev+16), regs = pciRead(dev+24);
    if ((fb & 7) || (regs & 15) || (fb & ~15u) != (L)video ||
        regs < 0x100000 || (regs & 4095) || (fb & ~15u) < 0x100000)
      continue;
    if (address) return;
    address = dev;
    mmio = regs;
  }
  if (!address) return;
  if ((pciRead(address+8) & 255) >= 2 &&
      *(volatile U *)((L)mmio + 0x604) != 0x1e1e1e1e) return;
  dispi = (volatile unsigned short *)((L)mmio + 0x500);
  U id = dispi[DISPI_ID], units = dispi[DISPI_MEMORY];
  if (id < 0xb0c0 || id > 0xb0c5 || !units || (units & (units-1))) return;
  L bytes = (L)units << 16;
  L base = pciRead(address+16) & ~15u;
  if (base != (L)video || base + bytes > 0x100000000ULL ||
      (base & (bytes-1)) || (mmio >= base && mmio < base+bytes) ||
      (L)pitch * H * sizeof(U) > bytes) return;
  vgaMemoryKiB = units * 64;
  vgaBase = (U *)base;
  // Program the active geometry in the kernel too. The screen size must not
  // jump when taking over from the firmware or entering a manual boot mode.
  if (!vgaFits(W,H) || !vgaSwitch(W,H)) {
    vgaMemoryKiB = 0;
    vgaBase = 0;
    return;
  }
  vgaBootW = W;
  vgaBootH = H;
  vgaActive = 1;
}
