// Uncompressed Windows BMP: indexed 8-bit, BGR24 and BGRX32.
enum { CW = 464, CH = 248, PIXELS = CW * CH, HEADER = 1078 };
typedef struct {
  B *data;
  int w, h, top, step, stride, offset, colors;
} Bitmap;
static int picture = -1, zoom = 1, panX, panY;
static int bitmap(int i, Bitmap *b) {
  if (i < 0 || i >= COUNT || nodes[i].type != BIN || hidden(i))
    return 0;
  B *p = (B *)files[i];
  U size = nodes[i].size;
  if (size < 54 || p[0] != 'B' || p[1] != 'M' || dword(p + 14) != 40 ||
      p[26] != 1 || p[27] || p[29] || dword(p + 30))
    return 0;
  int w = dword(p + 18), h = dword(p + 22), bits = p[28];
  if (w < 1 || w > 8192 || !h || h > 8192 || h < -8192 ||
      (bits != 8 && bits != 24 && bits != 32))
    return 0;
  U offset = dword(p + 10), count = bits == 8 ? dword(p + 46) : 0;
  if (bits == 8 && !count)
    count = 256;
  int stride = ((w * (bits / 8) + 3) / 4) * 4;
  if (count > 256 || offset < 54 + 4 * count || offset > size ||
      stride * (h < 0 ? -h : h) > size - offset)
    return 0;
  *b = (Bitmap){p, w, h < 0 ? -h : h, h < 0, bits / 8, stride, offset, count};
  return 1;
}
static U pixel(Bitmap *b, int x, int y) {
  B *p = b->data + b->offset + (b->top ? y : b->h - 1 - y) * b->stride +
         x * b->step;
  if (b->step == 1) {
    if (*p >= b->colors)
      return 0;
    p = b->data + 54 + 4 * (*p);
  }
  return p[0] | (p[1] << 8) | (p[2] << 16);
}
static void selectPicture(int i) {
  picture = i;
  zoom = 1;
  panX = panY = 0;
}
static void nextPicture(int delta) {
  Bitmap b;
  int start = picture < 0 ? (delta > 0 ? -1 : 0) : picture;
  for (int k = 1; k <= COUNT; k++) {
    int i = (start + delta * k + COUNT) % COUNT;
    if (bitmap(i, &b)) {
      selectPicture(i);
      return;
    }
  }
  selectPicture(-1);
}
static int showImage(int i) {
  Bitmap b;
  if (!bitmap(i, &b))
    return 0;
  selectPicture(i);
  openapp(VIEW);
  return 1;
}
static const U swatch[] = {0xffffff, 0x17203a, 0x50617c, 0x9bacc3,
                           0xe64262, 0xff8844, 0xffd24b, 0x99da56,
                           0x21956b, 0x27dbca, 0x50caff, 0x305ee7,
                           0x6543b9, 0xc283ff, 0xff80bb, 0x8c5841};
static U colorAt(int i) {
  if (i < 16)
    return swatch[i];
  i -= 16;
  return ((i / 36 * 51) << 16) | ((i / 6 % 6 * 51) << 8) | (i % 6 * 51);
}
static B pigment(U c) {
  for (int i = 0; i < 16; i++)
    if (swatch[i] == c)
      return i;
  return 16 + 36 * (((c >> 16) + 25) / 51) +
         6 * ((((c >> 8) & 255) + 25) / 51) + ((c & 255) + 25) / 51;
}
static B canvas[PIXELS], priorCanvas[PIXELS];
static int brush = 11, radius = 2, tool, undoReady, drawing, ax, ay, canvasX,
           canvasY, dirtyArt;
static char artName[48], *artStatus = "Новый рисунок";
static void checkpoint(void) {
  memcpy(priorCanvas, canvas, PIXELS);
  undoReady = 1;
  dirtyArt = 1;
  artStatus = "Не сохранено";
}
static void undoPaint(void) {
  if (!undoReady)
    return;
  for (int i = 0; i < PIXELS; i++) {
    B tmp = canvas[i];
    canvas[i] = priorCanvas[i];
    priorCanvas[i] = tmp;
  }
  dirtyArt = 1;
  artStatus = "Изменено";
}
static void stamp(int x, int y) {
  for (int j = -radius; j <= radius; j++)
    for (int i = -radius; i <= radius; i++)
      if (i * i + j * j <= radius * radius && (U)(x + i) < CW &&
          (U)(y + j) < CH)
        canvas[(y + j) * CW + x + i] = tool == 1 ? 0 : brush;
}
static void segment(int x, int y, int u, int v) {
  int n = max(max(x - u, u - x), max(y - v, v - y));
  if (!n) {
    stamp(x, y);
    return;
  }
  for (int j = 0; j <= n; j++)
    stamp(x + (u - x) * j / n, y + (v - y) * j / n);
}
static void bucket(int p) {
  static U queue[PIXELS];
  B from = canvas[p];
  if (from == brush)
    return;
  int n = 1;
  queue[0] = p;
  canvas[p] = brush;
  for (int j = 0; j < n; j++) {
    int t = queue[j], nb[] = {t - CW, t + CW, t % CW ? t - 1 : -1,
                              t % CW < CW - 1 ? t + 1 : -1};
    for (int k = 0; k < 4; k++)
      if ((U)nb[k] < PIXELS && canvas[nb[k]] == from) {
        canvas[nb[k]] = brush;
        queue[n++] = nb[k];
      }
  }
}
static void stroke(void) {
  int u = clamp(mx - canvasX, 0, CW - 1), v = clamp(my - canvasY, 0, CH - 1);
  if (tool == 2 || tool == 3)
    memcpy(canvas, priorCanvas, PIXELS);
  if (tool == 3) {
    segment(ax, ay, u, ay);
    segment(u, ay, u, v);
    segment(u, v, ax, v);
    segment(ax, v, ax, ay);
  } else
    segment(ax, ay, u, v);
  if (tool < 2) {
    ax = u;
    ay = v;
  }
}
static void put32(B *p, U value) {
  for (int i = 0; i < 4; i++)
    p[i] = value >> (8 * i);
}
static void saveArt(void) {
  if (!mounted) {
    artStatus = "Диск недоступен";
    return;
  }
  for (int j = 1; j <= COUNT; j++) {
    copy(artName, "Paint-");
    copy(artName + 6, num(j));
    copy(artName + length(artName), ".bmp");
    if (idByName(ROOT, artName) < 0)
      break;
  }
  int i = create(ROOT, artName, BIN);
  if (i < 0) {
    artStatus = "Нет места";
    return;
  }
  B *p = (B *)files[i];
  p[0] = 'B';
  p[1] = 'M';
  nodes[i].size = HEADER + PIXELS;
  put32(p + 2, nodes[i].size);
  put32(p + 10, HEADER);
  put32(p + 14, 40);
  put32(p + 18, CW);
  put32(p + 22, CH);
  p[26] = 1;
  p[28] = 8;
  put32(p + 34, PIXELS);
  for (int j = 0; j < 232; j++)
    put32(p + 54 + j * 4, colorAt(j));
  for (int j = 0; j < CH; j++)
    memcpy(p + HEADER + j * CW, canvas + (CH - 1 - j) * CW, CW);
  listDir();
  if (!syncVolume()) {
    artStatus = "Ошибка записи";
    return;
  }
  dirtyArt = 0;
  artStatus = artName;
  selectPicture(i);
  notify("Рисунок сохранён в /");
}
static void paint(int x, int y, int click) {
  char *tools[] = {"Кисть",   "Ластик", "Линия",  "Рамка",
                   "Заливка", "Размер", "Отмена", "Очистить"};
  if (click) {
    for (int j = 0; j < 16; j++)
      if (hit(x + 26 * j, y, 25, 34)) {
        brush = j;
        if (tool == 1)
          tool = 0;
        return;
      }
    if (hit(x + 427, y, 145, 34)) {
      saveArt();
      return;
    }
    for (int j = 0; j < 8; j++)
      if (hit(x + 476, y + 45 + j * 38, 100, 34)) {
        if (j < 5)
          tool = j;
        if (j == 5)
          radius = radius == 0 ? 2 : radius == 2 ? 4 : radius == 4 ? 8 : 0;
        if (j == 6)
          undoPaint();
        if (j == 7) {
          checkpoint();
          memset(canvas, 0, PIXELS);
        }
        return;
      }
    if (hit(x, y + 47, CW, CH)) {
      checkpoint();
      canvasX = x;
      canvasY = y + 47;
      ax = mx - x;
      ay = my - canvasY;
      if (tool == 4)
        bucket(ay * CW + ax);
      else {
        drawing = 1;
        stroke();
      }
    }
    return;
  }
  for (int j = 0; j < 16; j++) {
    int u = x + 26 * j;
    if (brush == j)
      card(u, y, 25, 34, mint);
    glass(u + 3, y + 5, 19, 24, 6, swatch[j], 256);
  }
  button(x + 427, y, 145, "Сохранить  S", 1);
  for (int j = 0; j < 8; j++)
    button(x + 476, y + 45 + j * 38, 100, tools[j], j == tool);
  for (int j = 0; j < CH; j++)
    for (int i = 0; i < CW; i++)
      dot(x + i, y + 47 + j, colorAt(canvas[j * CW + i]));
  if (front() == PAINT && hit(x, y + 47, CW, CH))
    glass(mx - radius, my - radius, 2 * radius + 1, 2 * radius + 1, radius,
          tool == 1 ? 0xffffff : swatch[brush], 160);
  txt(x, y + 311, dirtyArt ? muted : mint, artStatus);
  txt(txt(x + 218, y + 311, muted, "Кисть "), y + 311, white,
      num(radius * 2 + 1));
  txt(x + 330, y + 311, muted, "464 x 248");
}
static void viewer(int x, int y, int click) {
  int width = win[VIEW].full ? W : win[VIEW].w,
      height = win[VIEW].full ? workHeight : win[VIEW].h;
  int vw = width - 74, vh = height - 164;
  int ox = x - (width - 640) / 2, oy = y - (height - 420) / 2;
  Bitmap b;
  if (!bitmap(picture, &b))
    nextPicture(1);
  if (!bitmap(picture, &b)) {
    if (click) {
      if (hit(x + 180, y + 200, 210, 34))
        openapp(PAINT);
      return;
    }
    card(x, y, 575, 330, ink);
    text(x + 138, y + 76, white, "Нет изображений", 2);
    txt(x + 75, y + 145, muted, "Сохраните рисунок или импортируйте BMP с ПК.");
    button(x + 180, y + 200, 210, "Открыть Paint", 1);
    return;
  }
  y = oy;
  if (click) {
    if (hit(x, y, 52, 34))
      nextPicture(-1);
    if (hit(x + 60, y, 52, 34))
      nextPicture(1);
    if (hit(x + 348, y, 45, 34))
      zoom = max(1, zoom / 2);
    if (hit(x + 401, y, 45, 34))
      zoom = min(8, zoom * 2);
    if (hit(x + 454, y, 122, 34)) {
      checkpoint();
      memset(canvas, 0, PIXELS);
      int f = max(1, max((b.w + CW - 1) / CW, (b.h + CH - 1) / CH));
      int w = (b.w + f - 1) / f, h = (b.h + f - 1) / f;
      for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
          canvas[((CH - h) / 2 + j) * CW + (CW - w) / 2 + i] =
              pigment(pixel(&b, i * f, j * f));
      openapp(PAINT);
    }
    return;
  }
  button(x, y, 52, "<", 0);
  button(x + 60, y, 52, ">", 0);
  txt(x + 126, y + 8, white, clipName(nodes[picture].name, 23));
  button(x + 348, y, 45, "-", 0);
  button(x + 401, y, 45, "+", 0);
  button(x + 454, y, 122, "В Paint", 1);
  card(ox, y + 43, vw + 10, vh + 8, ink);
  int w = b.w, h = b.h;
  if (w > vw || h > vh) {
    if (w * vh > h * vw) {
      h = max(1, h * vw / w);
      w = vw;
    } else {
      w = max(1, w * vh / h);
      h = vh;
    }
  }
  w *= zoom;
  h *= zoom;
  int sx = max(0, (w - vw + 1) / 2), sy = max(0, (h - vh + 1) / 2);
  panX = clamp(panX, -sx, sx);
  panY = clamp(panY, -sy, sy);
  for (int j = 0; j < vh; j++) {
    int v = j + (h - vh) / 2 + panY;
    if ((U)v >= h)
      continue;
    for (int i = 0; i < vw; i++) {
      int u = i + (w - vw) / 2 + panX;
      if ((U)u < w)
        dot(ox + 5 + i, y + 47 + j, pixel(&b, u * b.w / w, v * b.h / h));
    }
  }
  y += height - 420;
  int t = txt(x, y + 318, mint, num(b.w));
  t = txt(t, y + 318, muted, " x ");
  txt(t, y + 318, mint, num(b.h));
  txt(txt(x + 138, y + 318, white, num(zoom)), y + 318, muted,
      "x   WASD   Сдвиг    Стрелки   Фото");
}
