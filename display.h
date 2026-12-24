// UEFI Graphics Output Protocol. Firmware services are used only before exit.
enum { MAX_WIDTH = 3840, MAX_HEIGHT = 2160 };
static int W, H;
static U *buf[MAX_HEIGHT], *wall, *presented, *underWindow;
static L surfaceBytes;
static U preferredW, preferredH, modeCount;
static int edidFound;
static int displayValid;
#ifdef APERTUM_VM
static int svgaUpdate(int, int, int, int);
static void xCollect(void);
#endif
typedef struct {
  U size;
  B *bytes;
} Edid;
static void preferredDisplay(Fn *bs, void *handle) {
  U guid[] = {0xbd8c1056, 0x44ec9f36, 0x33a6a892, 0x8679817f};
  Edid *edid = 0;
  if (bs[19](handle, guid, &edid) || !edid || edid->size < 128 || !edid->bytes)
    return;
  B *e = edid->bytes, sum = 0;
  for (int j = 0; j < 128; j++)
    sum += e[j];
  if (sum || e[0] || e[7] || !(e[54] | e[55]))
    return;
  for (int j = 1; j <= 6; j++)
    if (e[j] != 255)
      return;
  U w = e[56] | ((e[58] & 240) << 4), h = e[59] | ((e[61] & 240) << 4);
  if (w >= 1024 && h >= 720) {
    preferredW = w;
    preferredH = h;
    edidFound = 1;
  }
}
static int compatible(const Info *i) {
  if (!i || i->w < 1024 || i->h < 720 || i->w > MAX_WIDTH ||
      i->h > MAX_HEIGHT || i->pitch < i->w)
    return 0;
  return i->format < 2 || (i->format == 2 && i->mask[1] == 0xff00 &&
                           ((i->mask[0] == 255 && i->mask[2] == 0xff0000) ||
                            (i->mask[2] == 255 && i->mask[0] == 0xff0000)));
}
static U requestedWidth;
static int safeBoot;
static int displayInit(Fn *bs, void *table) {
  U id[] = {0x9042a9de, 0x4a3823dc, 0xde7afb96, 0x6a5180d0};
  void *handle = *(void **)((B *)table + 56);
  GOP *g = 0;
  if (bs[19](handle, id, &g) && bs[40](id, 0, &g))
    return 0;
  if (!g || !g->m || !g->m->i)
    return 0;
  modeCount = edidFound = displayValid = 0;
  preferredW = g->m->i->w;
  preferredH = g->m->i->h;
  preferredDisplay(bs, handle);
  if (preferredW < 1024 || preferredH < 720) {
    preferredW = 1920;
    preferredH = 1080;
  }
  // Keep the best candidates so a rejected mode can fall back without cropping.
  U ranks[16] = {0}, modes[16];
  for (U j = 0; j < g->m->count; j++) {
    Info *i = 0;
    L len = 0;
    if (g->query(g, j, &len, &i))
      continue;
    if (len >= sizeof(Info) && compatible(i)) {
      modeCount++;
      U score = i->w * i->h;
      if (requestedWidth && i->w==requestedWidth && i->h==(requestedWidth==1024?768:720)) score+=50000000;
      if (i->w <= preferredW && i->h <= preferredH) {
        score += 10000000;
        L a = (L)i->w * preferredH, b = (L)i->h * preferredW;
        if ((a > b ? a - b : b - a) * 100 <= b)
          score += 10000000;
      }
      for (int k = 0; k < 16; k++)
        if (score > ranks[k]) {
          for (int q = 15; q > k; q--) {
            ranks[q] = ranks[q - 1];
            modes[q] = modes[q - 1];
          }
          ranks[k] = score;
          modes[k] = j;
          break;
        }
    }
    if (i)
      bs[9](i);
  }
  for (int k = 0; k < 16 && ranks[k]; k++) {
    if (g->m->current != modes[k] && g->set(g, modes[k]))
      continue;
    Info *i = g->m->i;
    if (!compatible(i) || !g->m->fb || g->m->bytes < (L)i->pitch * i->h * 4)
      continue;
    surfaceBytes = (L)i->w * i->h * 4;
    U *base = 0;
    if (((L (*)(U, L, void **))bs[8])(2, surfaceBytes * 4, (void **)&base))
      continue;
    W = i->w;
    H = i->h;
    pitch = i->pitch;
    video = g->m->fb;
    swapRGB = i->format == 0 || (i->format == 2 && i->mask[0] == 255);
    for (int y = 0; y < H; y++)
      buf[y] = base + y * W;
    wall = base + W * H;
    presented = wall + W * H;
    underWindow = presented + W * H;
    return 1;
  }
  return 0;
}
// Apply an explicit boot-menu mode after the user has seen the picker.
static int displayBootMode(Fn *bs, void *table, int graphics) {
  if (graphics && (!requestedWidth ||
                   (W == requestedWidth && H == (requestedWidth == 1024 ? 768 : 720))))
    return 1;
  if (graphics)
    bs[9](buf[0]);
  return displayInit(bs, table);
}
static U nativeColor(U c) {
  return swapRGB ? ((c >> 16) | (c & 65280) | ((c & 255) << 16)) : c;
}
static void presentDisplay(int left, int top, int right, int bottom) {
#ifdef APERTUM_VM
  int changed = 0;
#endif
  for (int j = top; j < bottom; j++) {
#ifdef APERTUM_VM
    if (!(j&63)) xCollect();
#endif
    U *last = presented + j * W, *outRow = video + j * pitch, *row = buf[j];
    for (int i = left; i < right; i++) {
      U c = row[i];
      if (displayValid && last[i] == c)
        continue;
      last[i] = c;
      outRow[i] = nativeColor(c);
#ifdef APERTUM_VM
      changed = 1;
#endif
    }
  }
  displayValid = 1;
#ifdef APERTUM_VM
  if (changed && !svgaUpdate(left, top, right, bottom)) {
    // Rewrite the frame once so the re-enabled device traces see every pixel.
    presentDisplay(0, 0, W, H);
  }
#endif
}
