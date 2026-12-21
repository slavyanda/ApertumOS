// Horizon software compositor. Opacity is in units of 1/256.
static int palette, solid, still, background, popup, px, py, sizing = -1;

static U white, muted, mint, ink, panel, light;
static void colors(void) {
  static const U tones[][6] = {
      {0xf6faff, 0xb6c6df, 0x78efdc, 0x0b1326, 0x17243b, 0x2b405b},
      {0xfff8ff, 0xd3c2e8, 0xe5b2ff, 0x1d152c, 0x302440, 0x49385f},
      {0xf6ffff, 0xb5d6d1, 0xffd18a, 0x091f25, 0x133439, 0x265054}};
  const U *p = tones[palette];
  white = p[0];
  muted = p[1];
  mint = p[2];
  ink = p[3];
  panel = p[4];
  light = p[5];
}
// Subpixel coverage at rounded corners, solid spans through the middle.
static void glass(int x, int y, int w, int h, int r, U color, int alpha) {
  r = min(r, min(w, h) / 2);
  for (int j = max(0, -y); j < min(h, H - y); j++) {
    int dy = max(0, r * 2 - 1 - 2 * min(j, h - 1 - j));
    int edge = dy ? r : 0;
    for (int i = max(0, -x); i < min(w, W - x); i++) {
      int a = alpha;
      if (i < edge || i >= w - edge) {
        int dx = r * 2 - 1 - 2 * min(i, w - 1 - i);
        int d = 4 * r * r - dx * dx - dy * dy;
        if (d <= -4 * r)
          continue;
        if (d < 4 * r)
          a = a * (d + 4 * r) / (8 * r);
      }
      U *p = &buf[y + j][x + i];
      *p = a == 256 ? color : mix(*p, color, a);
    }
  }
}
static void card(int x, int y, int w, int h, U c) {
  glass(x, y, w, h, 9, c, 256);
}
static void surface(int x, int y, int w, int h, U c, int active) {
  // Visit only the narrow shadow band, skipping the whole interior.
  if (!solid) {
    for (int j = max(-10, -y); j < min(h + 22, H - y); j++) {
      int dy = max(0, max(24 - j, j - h + 25));
      for (int i = max(-16, -x); i < min(w + 16, W - x); i++) {
        if (!dy && i == 18)
          i = w - 18;
        if (x + i >= W)
          break;
        int dx = max(0, max(18 - i, i - w + 19));
        int d = dx * dx + dy * dy;
        int a = clamp(34 * 34 - d, 0, 832) * clamp(d, 0, 324) / 324;
        if (a) {
          U *p = &buf[y + j][x + i];
          *p = mix(*p, 0x030916, a * a / 6400);
        }
      }
    }
  }
  glass(x, y, w, h, 18, active ? mint : muted, solid ? 256 : 65);
  glass(x + 1, y + 1, w - 2, h - 2, 17, c, solid ? 256 : 232);
}
// Quadratic arcs, with a separate gradient on each ridge.
U rnd(void);
static void dunes(void) {
  for (int x = 0; x < W; x++) {
    int u = (x - W * 732 / 1024) * 768 / H;
    for (int y = 0; y < H; y++) {
      int sy = y * 768 / H;
      int dy = sy - 242, d = u * u + dy * dy;
      U c = mix(0x261850, 0xe56e86, sy * 256 / 434);
      c = mix(c, 0xffbb79, 190 - d / 500);
      if (d < 9409)
        c = mix(0xfff3cf, 0xffb979, sy - 130);
      if (sy < 190 && rnd() % 1340 == 0)
        c = 0xffeedf;
      buf[y][x] = mix(c, 0xffffff, rnd() % 6);
    }
    for (int k = 0; k < 6; k++) {
      int a = x * 1024 / W - (k % 2 ? 880 : 140) - 34 * k;
      int edge = (312 + k * 63 + a * a / 6200) * H / 768;
      U ridge = mix(0xfa9779, 0x291e53, k * 47 + 22);
      for (int y = edge; y < H; y++)
        buf[y][x] = mix(ridge, 0x120e32, min(244, (y - edge) * 2 + k * 8));
    }
  }
}
static void aurora(void) {
  for (int x = 0; x < W; x++) {
    int a = x * 1024 / W - 760, b = x * 1024 / W - 280;
    int wave = 152 + a * a / 2300 - b * b / 5100;
    for (int y = 0; y < H; y++) {
      int sy = y * 768 / H;
      int d = sy - wave, e = sy - 340 - b * b / 3000;
      U c = mix(0x090f33, 0x184776, sy / 2);
      c = mix(c, 0x855bfc, 185 - e * e / 100);
      c = mix(c, 0x35edd1, 210 - d * d / (d < 0 ? 86 : 18));
      c = mix(c, 0x080e28, sy - 390);
      if (sy < 400 && rnd() % 840 == 0)
        c = mix(c, 0xffffff, 110 + rnd() % 145);
      buf[y][x] = mix(c, 0xffffff, rnd() % 6);
    }
  }
}
