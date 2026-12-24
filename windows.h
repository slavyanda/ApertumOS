void window(int id) {
  int a=appFor(id);
  if (id>=APP_END) {
    exchangeView(id);
    if (a==FILES) refreshFolder();
  }
  Window t = win[id];
  int x = t.full ? 0 : t.x, y = t.full ? 0 : t.y, w = t.full ? W : t.w,
      h = t.full ? workHeight : t.h;
  if (!still && !t.full && drag != id && sizing != id)
    y += t.lift * t.lift / 10;
  surface(x, y, w, h, panel, id == front());
  glass(x + 2, y + 2, w - 4, 44, 16, id == front() ? light : ink,
        solid ? 256 : 198);
  if (!t.full)
    for (int j = 0; j < 3; j++)
      for (int i = 0; i <= j; i++)
        box(x + w - 10 - 4 * i, y + h - 10 - 4 * (j - i), 2, 2,
            hit(x + w - 22, y + h - 22, 22, 22) ? mint : muted);
  titleStrip(id,x,y,w,0);
  for (int j = 0; j < 3; j++) {
    int u = x + w - 126 + 42 * j;
    int hover = hit(u, y, 42, 46);
    card(u + 2, y + 5, 37, 36, hover ? (j == 2 ? 0xc44050 : 0x487095) : panel);
    if (j == 0)
      box(u + 13, y + 25, 15, 2, white);
    if (j == 1) {
      if (t.full) {
        box(u + 16, y + 13, 13, 12, white);
        box(u + 17, y + 14, 11, 10, panel);
      }
      box(u + 12, y + 16, 14, 12, white);
      box(u + 13, y + 18, 12, 9, panel);
    }
    if (j == 2)
      for (int z = 0; z < 12; z++) {
        box(u + 14 + z, y + 16 + z, 2, 2, white);
        box(u + 25 - z, y + 16 + z, 2, 2, white);
      }
  }
  int originX=x,originY=y;
  x += 28;
  y += 66;
  if (a != NOTE && a != TERM && a != BROWSER) {
    x += (w - 640) / 2;
    y += (h - 420) / 2;
  }
  if (a == CALC)
    calculator(x, y, 0);
  if (a == PAINT)
    paint(x, y, 0);
  if (a == VIEW)
    viewer(x, y, 0, w, h);
  if (a == GAMES)
    games(x, y, 0);
  if (a == BROWSER)
    browserWindow(x, y, w, h, 0);
  if (a == HOME) {
    text(x,y+6,white,details?"О системе":"Добро пожаловать",2);
    txt(x,y+54,liveMode?mint:muted,liveMode?"Live   Файлы хранятся до перезагрузки":"Apertum OS   Horizon");
    if (details) {
      char *keys[]={"Версия","Архитектура","Свободно при старте","Экран"};
      for(int i=0;i<4;i++) txt(x,y+109+37*i,muted,keys[i]);
      txt(x+248,y+109,white,"Native " NATIVE_VERSION);
      txt(x+248,y+146,white,"x86-64");
      txt(txt(x+248,y+183,white,num(ram/256)),y+183,white," МиБ");
      int pw=txt(x+248,y+220,white,num(W));
      txt(txt(pw,y+220,white," x "),y+220,white,num(H));
    } else {
      for(int i=0;i<6;i++) {
        int u=x+196*(i%3),v=y+102+79*(i/3);
        card(u,v,184,66,hit(u,v,184,66)?light:ink);
        icon(quick[i],u+12,v+16);
        txt(u+56,v+24,white,title[quick[i]]);
      }
      button(x+390,y+282,186,"Все приложения",1);
    }
    button(x,y+282,175,details?"Назад":"О системе",0);
  }
  if (a == FILES) {
    if(w>=800 && !form && pkgView<0){placesPanel(x-80,y,0);x+=80;}
    explorer(x, y);
    if (pkgView < 0 && !form) fileStatus(x,y+336,0);
  }
  if (a >= A1_END && a < APP_END) nativeWindow(a,x,y);
  else if (a >= BUILTIN)
    processWindow(a, x, y);
  if (a == NOTE)
    noteWindow(x, y, w, h, 0);
  if (a == TERM) {
    card(x - 10, y - 6, w - 36, h - 74, ink);
    int rows = termRows(h);
    scrollRows = min(scrollRows,max(0,terminalLines()-rows));
    for (int i = 0; i < rows; i++)
      txt(x, y + i * 26, white, logbuf[LOG_ROWS - rows - scrollRows + i]);
    y += (rows - 10) * 26;
    txt(x, y + 274, mint, "$");
    int start = tailStart(line, cursor, 55), column = 0;
    for (int i = start; i < cursor; i = step(line, i))
      column++;
#ifdef APERTUM_ASYNC
    if (streamActive() && !*line) {
      int end=txt(x+34,y+274,mint,"I/O   ");
      end=txt(end,y+274,white,num((U)(stream.done*100/stream.length)));
      txt(end,y+274,muted,"%     Можно вводить команды    Ctrl+C   отменить");
    } else
#endif
    txt(x + 20, y + 274, white, clipName(line + start, 60));
    box(x + 20 + 9 * column, y + 274, 2, 18, mint);
    if (scrollRows)
      txt(txt(x,y+314,mint,"PgDn   К последним строкам     Сдвиг "),y+314,mint,num(scrollRows));
    else
      txt(x,y+314,muted,ru ? "RU   Alt+Shift    Ctrl+стрелки   Слова    PgUp   Вывод"
                               : "EN   Alt+Shift    Ctrl+стрелки   Слова    PgUp   Вывод");
  }
  if (a == SET)
    settings(x, y);
  if (a == TIMER) {
    text(x, y + 42, mint, num(elapsed), 3);
    txt(x, y + 99, white, "Секунд");
    button(x, y + 130, 145, running ? "Пауза" : "Старт", 1);
    button(x + 160, y + 130, 145, "Сброс", 0);
    txt(x, y + 204, muted, "Секундомер работает и в свёрнутом окне.");
  }
  drawWindowScroll(id,a,originX,originY,w,h);
  if (id>=APP_END) exchangeView(id);
}
// The software cursor lives only in VRAM. Both RAM surfaces stay clean.
static void pointerFrame(void) {
  static int ox = -1, oy;
  int visible=!lock;
#ifdef APERTUM_NATIVE
  visible=visible || accountPrompt || profiled();
#endif
  if (svgaPointer(mx, my, visible, white, ink))
    return;
  if (ox>=0) vgDamage(ox,oy,ox+POINTER_W,oy+POINTER_H);
  if (ox >= 0)
    for (int y = oy; y < min(H, oy + POINTER_H); y++)
      for (int x = ox; x < min(W, ox + POINTER_W); x++)
        video[y * pitch + x] = nativeColor(buf[y][x]);
  ox = visible ? mx : -1;
  oy = my;
  if (!visible) { vgPresent(); return; }
  for (int j = 0; j < POINTER_H && my + j < H; j++)
    for (int i = 0; i < POINTER_W && mx + i < W; i++) {
      U color = pointerPixel(i, j, white, ink);
      if (color)
        video[(my + j) * pitch + mx + i] = nativeColor(color & 0xffffff);
    }
  vgDamage(mx,my,mx+POINTER_W,my+POINTER_H);
  vgPresent();
}
static void copyPixels(U *dst, U *src, L count) {
  // These are disjoint RAM surfaces. Full lines can use wide loads and
  // stores, even on a software CPU that interprets REP one pixel at a time.
  while (count>=16) {
    __builtin_memcpy(dst,src,16*sizeof *dst);
    dst+=16;
    src+=16;
    count-=16;
  }
  while (count--) *dst++=*src++;
}
