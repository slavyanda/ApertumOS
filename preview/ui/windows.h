void window(int a) {
  Window t = win[a];
  int x = t.full ? 0 : t.x, y = t.full ? 40 : t.y, w = t.full ? W : t.w,
      h = t.full ? workHeight : t.h;
  if (!still && !t.full && drag != a && sizing != a)
    y += t.lift * t.lift / 10;
  surface(x, y, w, h, panel, a == front());
  glass(x + 2, y + 2, w - 4, 44, 16, a == front() ? light : ink,
        solid ? 256 : 198);
  if (!t.full)
    for (int j = 0; j < 3; j++)
      for (int i = 0; i <= j; i++)
        box(x + w - 10 - 4 * i, y + h - 10 - 4 * (j - i), 2, 2,
            hit(x + w - 22, y + h - 22, 22, 22) ? mint : muted);
  U dots[]={0xfc635d,0xffbd45,0x32c956};
  for(int j=0;j<3;j++){
    int u=x+10+j*24,hot=hit(u,y+8,24,30);
    glass(u+5,y+16,14,14,7,a==front()||hot?dots[j]:muted,256);
    if(hot)txt(u+8,y+13,0x25354b,j==0?"x":j==1?"-":"+");
  }
  txt(x+99,y+14,white,clipName(title[a],26));
  if(a==FILES||a==TERM){
    txt(x+208,y+14,muted,(a==FILES&&trashView)?"Корзина":displayPath(cwd,min(48,(w-329)/9)));
    txt(x+w-102,y+14,ioError?0xe45151:mint,ioError?"Сбой":liveMode?"В RAM":"На диске");
  }
  x += 28;
  y += 66;
  if (a != NOTE && a != TERM) {
    x += (w - 640) / 2;
    y += (h - 420) / 2;
  }
  if (a == CALC)
    calculator(x, y, 0);
  if (a == PAINT)
    paint(x, y, 0);
  if (a == VIEW)
    viewer(x, y, 0);
  if (a == GAMES)
    games(x, y, 0);
  if (a == HOME) {
    text(x,y+6,white,details?"О системе":"Добро пожаловать",2);
    txt(x,y+54,liveMode?mint:muted,liveMode?"Live   Файлы хранятся до перезагрузки":"Apertum OS   Horizon PC / UEFI");
    if (details) {
      char *keys[]={"Версия","Архитектура","Свободно при старте","Экран"};
      for(int i=0;i<4;i++) txt(x,y+109+37*i,muted,keys[i]);
      txt(x+248,y+109,white,"Horizon 0.7.9 PC");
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
    if (pkgView < 0 && !form)
      txt(x, y + 330, muted,
          *notice ? clipName(notice,60)
          : trashView
              ? "Enter Вернуть   Del Навсегда   I Свойства   B Назад"
              : "Пробел  Просмотр    R  Имя    Ctrl+C / V    Del  В корзину");
  }
  if (a >= BUILTIN)
    processWindow(a, x, y);
  if (a == NOTE) {
    txt(x, y, mint, clipName(nodes[file].name, 30));
    txt(x + 284, y, muted, "F7   RU / EN");
    txt(x + 510, y, white, ru ? "RU" : "EN");
    editor(x, y + 36, (w - 80) / 9, 13 + (h - 420) / 21);
    txt(txt(x, y + h - 102, muted, num(length(files[file]))), y + h - 102,
        muted,
        ioError ? " / 131071 байт    Ошибка записи"
                : liveMode ? " / 131071 байт    В RAM до перезапуска" : " / 131071 байт    Сохранено на диск");
  }
  if (a == TERM) {
    card(x - 10, y - 6, w - 36, h - 74, 0x13223b);
    int rows = termRows(h);
    scrollRows = min(scrollRows,LOG_ROWS-rows);
    for (int i = 0; i < rows; i++)
      txt(x, y + i * 26, 0xe7efff, logbuf[LOG_ROWS - rows - scrollRows + i]);
    y += (rows - 10) * 26;
    txt(x, y + 274, 0x64eacc, "$");
    int start = tailStart(line, cursor, 55), column = 0;
    for (int i = start; i < cursor; i = step(line, i))
      column++;
    txt(x + 20, y + 274, 0xe7efff, clipName(line + start, 60));
    box(x + 20 + 9 * column, y + 274, 2, 18, 0x64eacc);
    if (scrollRows)
      txt(txt(x,y+314,mint,"PgDn   К последним строкам     Сдвиг "),y+314,mint,num(scrollRows));
    else
      txt(x,y+314,0xb4c7e4,termRu ? "RU   F7 / EN    Ctrl+стрелки   Слова    PgUp   Вывод"
                               : "EN   F7 / RU    Ctrl+стрелки   Слова    PgUp   Вывод");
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
}
// The software cursor lives only in VRAM. Both RAM surfaces stay clean.
static void pointerFrame(void) {
  static int ox = -1, oy;
  if (ox >= 0)
    for (int y = oy; y < min(H, oy + 21); y++)
      for (int x = ox; x < min(W, ox + 11); x++)
        video[y * pitch + x] = nativeColor(buf[y][x]);
  ox = lock ? -1 : mx;
  oy = my;
  if (lock)
    return;
  for (int j = 0; j < 21 && my + j < H; j++)
    for (int i = 0; i <= j * 2 / 3 && mx + i < W; i++)
      if (j < 15 || i < 6)
        video[(my + j) * pitch + mx + i] =
            nativeColor(i && i < j * 2 / 3 && j < 19 ? white : ink);
}
static void copyPixels(U *dst, U *src, L count) {
  asm volatile("rep movsl" : "+D"(dst), "+S"(src), "+c"(count)::"memory");
}
