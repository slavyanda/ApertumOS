// Horizon software compositor. Opacity is in units of 1/256.
static int palette, solid, still, background, popup, px, py, sizing = -1;

static U white, muted, mint, ink, panel, light;
static void colors(void) {
  static const U tones[][6] = {
      {0x142844, 0x455b73, 0x1265c5, 0xf4f8fc, 0xffffff, 0xe4edf7},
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
// Two pixels per store, also for spans starting on odd columns.
typedef unsigned long long StylePair __attribute__((may_alias,aligned(4)));
static inline void fillSpan(U *p, int n, U color) {
  StylePair pair=(StylePair)color<<32 | color;
  for (;n>=8;n-=8,p+=8) {
    *(StylePair *)(p+0)=pair;
    *(StylePair *)(p+2)=pair;
    *(StylePair *)(p+4)=pair;
    *(StylePair *)(p+6)=pair;
  }
  for (;n>0;n--) *p++=color;
}
static inline void glassCorner(U *row,int x,int w,int r,int dy,int lo,int hi,U color,int alpha) {
  for (int i=lo;i<hi;i++) {
    int dx=2*r-1-2*min(i,w-1-i);
    int d=4*r*r-dx*dx-dy*dy;
    if (d<=-4*r) continue;
    int a=d<4*r ? alpha*(d+4*r)/(8*r) : alpha;
    U *p=row+(x+i);
    *p=a==256 ? color : mix(*p,color,a);
  }
}
// For a one-pixel rim, retain all corner pixels behind the antialiased
// inner edge. The opaque inset replaces every other interior pixel.
static void glassLayer(int x,int y,int w,int h,int r,U color,int alpha,int rim) {
  int lo=max(0,-x), hi=min(w,W-x);
  if (lo>=hi) return;
  r=min(r,min(w,h)/2);
  for (int j=max(0,-y);j<min(h,H-y);j++) {
    U *row=buf[y+j];
    int dy=2*r-1-2*min(j,h-1-j);
    int edge=dy>0 ? r : 0;
    if (edge) {
      glassCorner(row,x,w,r,dy,lo,min(hi,edge),color,alpha);
      glassCorner(row,x,w,r,dy,max(lo,w-edge),hi,color,alpha);
    }
    if (rim && j && j+1<h) {
      if (!edge) {
        if (!lo) row[x]=alpha==256 ? color : mix(row[x],color,alpha);
        if (hi==w && w>1) row[x+w-1]=alpha==256 ? color : mix(row[x+w-1],color,alpha);
      }
      continue;
    }
    int start=max(lo,edge), end=min(hi,w-edge);
    if (start>=end) continue;
    U *p=row+(x+start);
    if (alpha==256) fillSpan(p,end-start,color);
    else for (int i=start;i<end;i++,p++) *p=mix(*p,color,alpha);
  }
}
static void glass(int x,int y,int w,int h,int r,U color,int alpha) {
  glassLayer(x,y,w,h,r,color,alpha,0);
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
        if (!dy && i >= 18 && i < w - 18)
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
  glassLayer(x, y, w, h, 18, active ? mint : muted, solid ? 256 : 65, solid || !palette);
  glass(x + 1, y + 1, w - 2, h - 2, 17, c, solid || !palette ? 256 : 232);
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
