static int rtc(int);
// Shared geometry for drawing and hit testing.
#define midX ((W - 1024) / 2)
#define midY ((H - 768) / 2)
#define dockY (H - 72)
#define workHeight (dockY - 40)
#define dockX 0
#define menuY (H - 768)
enum { LOG_ROWS = 80 };
int min(int a, int b) { return a < b ? a : b; }
int max(int a, int b) { return a > b ? a : b; }
int clamp(int x, int a, int b) { return min(max(x, a), b); }
U mix(U a, U b, int t) {
  t = clamp(t, 0, 256);
  return ((((a & 0xff00ff) * (256 - t) + (b & 0xff00ff) * t) >> 8) & 0xff00ff) |
         ((((a & 0xff00) * (256 - t) + (b & 0xff00) * t) >> 8) & 0xff00);
}
void dot(int x, int y, U c) {
  if ((U)x < W && (U)y < H)
    buf[y][x] = c;
}
void box(int x, int y, int w, int h, U c) {
  for (int j = max(y, 0); j < min(H, y + h); j++)
    for (int i = max(x, 0); i < min(W, x + w); i++)
      buf[j][i] = c;
}
#include "style.h"
int theme;
U seed = 139;
U rnd() {
  seed = seed * 1664525 + 1013904223;
  return seed >> 16;
}
void landscape() {
  U sky[] = {0x2a5590, 0x092e47, 0x271842},
    haze[] = {0xffbf93, 0x439594, 0xb05d89},
    sun[] = {0xffd1ab, 0xacebc9, 0xff945d};
  seed = 139;
  if (background) {
    if (background == 1)
      aurora();
    else
      dunes();
    memcpy(wall, buf[0], surfaceBytes);
    return;
  }
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      int sy = y * 768 / H;
      U c = sy < 260 ? mix(sky[theme], haze[theme], sy)
                     : mix(haze[theme], sun[theme], (sy - 260) * 2);
      int sx = (x - W * 899 / 1024) * 768 / H;
      int d = sx * sx + (sy - 212) * (sy - 212);
      c = mix(c, 0xffdfaa, 130 - d / 220);
      if (d < 2209)
        c = 0xfff7dc;
      if (theme && sy < 210 && rnd() % 970 == 0)
        c = 0xfffaff;
      buf[y][x] = mix(c, white, rnd() % 7);
    }
  int peaks[][10] = {{328, 297, 344, 266, 326, 302, 383, 335, 375, 282},
                     {374, 348, 406, 361, 432, 362, 406, 394, 344, 415},
                     {478, 412, 444, 478, 429, 484, 467, 414, 455, 367},
                     {482, 536, 502, 567, 523, 481, 521, 555, 499, 469},
                     {545, 576, 632, 590, 641, 572, 599, 570, 527, 486}};
  for (int k = 0; k < 5; k++) {
    int noise = 0;
    for (int x = 0; x < W; x++) {
      int sx = x * 1024 / W;
      int *p = peaks[k] + sx / 114;
      noise = clamp(noise + (int)(rnd() % 5) - 2, -8, 8);
      int top = (p[0] + (p[1] - p[0]) * (sx % 114) / 114) * H / 768 + noise;
      U col = mix(0x0d284c, haze[theme], 174 - k * 40);
      for (int y = top; y < H; y++)
        buf[y][x] = mix(col, sky[theme], (y - top) / 2);
      if (k >= 3 && rnd() % 6 == 0) {
        int h = 5 + rnd() % (k == 4 ? 35 : 18);
        for (int j = 0; j < h; j++) {
          int r = j / 4 * (5 + j % 4) / 8;
          box(x - r, top - h + j, 2 * r + 1, 1, col);
        }
      }
    }
  }
  if(!theme) {
    int lake=H*64/100;
    for(int y=lake;y<H;y++){
      int depth=(y-lake)*255/(H-lake), ripple=rnd()%9;
      for(int x=0;x<W;x++){
        int source=clamp(2*lake-y-1+(int)(rnd()%4)+ripple,0,lake-1);
        buf[y][x]=mix(buf[source][x],0x14355a,68+depth/2+ripple*3);
      }
    }
  }
  memcpy(wall, buf[0], surfaceBytes);
}
int length(const char *s) {
  int i = 0;
  while (s[i])
    i++;
  return i;
}
void copy(char *d, const char *s) {
  while ((*d++ = *s++))
    ;
}
int eq(char *a, char *b) {
  while (*a && *a == *b)
    a++, b++;
  return *a == *b;
}
int text(int x, int y, U c, const char *s, int scale) {
  while (*s) {
    int a = (B)*s++;
    if ((a == 208 || a == 209) && *s)
      a = ((a & 31) * 64 + (*s++ & 63)) - 784;
    if (a == 241)
      a = 320;
    if (a < 0 || a >= 322)
      a = '?';
    const B *mask = scale == 1 ? glyph1[a] : scale == 2 ? glyph2[a] : glyph3[a];
    for (int j = 0; j < 18 * scale; j++)
      for (int i = 0; i < 10 * scale; i++) {
        int t = *mask++;
        if (t && (U)(x + i) < W && (U)(y + j) < H) {
          U *p = &buf[y + j][x + i];
          *p = mix(*p, c, t);
        }
      }
    x += 9 * scale;
  }
  return x;
}
#define txt(x, y, c, s) text(x, y, c, s, 1)
char *num(int n) {
  static char a[16];
  int i = 15;
  do {
    a[--i] = '0' + n % 10;
    n /= 10;
  } while (n);
  return a + i;
}
void time2(char *s, int n) {
  s[0] = '0' + n / 10;
  s[1] = '0' + n % 10;
}
enum {
  HOME,
  FILES,
  NOTE,
  TERM,
  SET,
  TIMER,
  CALC,
  PAINT,
  VIEW,
  GAMES,
  BUILTIN,
  N = BUILTIN + 4
};
char *title[N] = {"Обзор",     "Файлы",      "Блокнот",     "Терминал",
                  "Настройки", "Секундомер", "Калькулятор", "Paint",
                  "Галерея",   "Игры",       "A1",          "A1",
                  "A1",        "A1"};
U accent[N] = {0x78efdc, 0xffc674, 0xaab8ff, 0x80dafb, 0xf2a4d5,
               0xbde78b, 0xffad81, 0x83ead4, 0xa9caff, 0xd1afff,
               0x78efdc, 0xffcb98, 0xffadc8, 0xacebff};
typedef struct {
  int x, y, shown, full, active, w, h, lift;
} Window;
Window win[N];
static Window initialWindow(int i) {
  return (Window){i==FILES ? (W-800)/2 : midX + 192 + (i % 5) * 32,
                  i==FILES ? (H-420)/2-12 : midY + 132 + (i % 5) * 28,
                  0,
                  0,
                  0,
                  i==FILES?800:640,
                  420,
                  0};
}
int order[N], mx = 850, my = 510, held, drag = -1, dx, dy, menu, speed = 1;
int front() {
  for (int i = N - 1; i >= 0; i--)
    if (win[order[i]].shown)
      return order[i];
  return -1;
}
int desktopMode, uptime, started[N];
static int desk, owner[N], visible[N], autoTheme;
static int scrollback, settingsPage;
static B commandRow[LOG_ROWS];
static void changeDesk(int next) {
  if(next==desk || next<0 || next>=3) return;
  for(int i=0;i<N;i++){
    if(owner[i]==desk)visible[i]=win[i].shown;
    win[i].shown=win[i].active && owner[i]==next && visible[i];
  }
  desk=next;menu=popup=desktopMode=0;drag=sizing=-1;
}
static int recent[2]={-1,-1};
void openapp(int a) {
  if(a<BUILTIN && a!=recent[0]) {recent[1]=recent[0];recent[0]=a;}
  owner[a]=desk;
  desktopMode = 0;
  if (!win[a].active)
    started[a] = uptime;
  win[a].active = 1;
  int i = 0;
  while (order[i] != a)
    i++;
  for (; i < N - 1; i++)
    order[i] = order[i + 1];
  order[i] = a;
  if (!win[a].shown && !still)
    win[a].lift = 14;
  win[a].shown = 1;
  popup = 0;
  menu = 0;
}
// Keep the hit regions of the last composed frame for pointer-only updates.
typedef struct {
  int x, y, w, h;
} Region;
static Region regions[512];
static int recording, regionCount;
static int hoverChanged(int x, int y) {
  if (regionCount == 512)
    return 1;
  for (int k = 0; k < regionCount; k++) {
    Region r = regions[k];
    if ((x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) !=
        (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h))
      return 1;
  }
  return 0;
}
int hit(int x, int y, int w, int h) {
  if (recording && regionCount < 512)
    regions[regionCount++] = (Region){x, y, w, h};
  return mx >= x && mx < x + w && my >= y && my < y + h;
}
void button(int x, int y, int w, char *s, int sel) {
  card(x, y, w, 34,
       sel                ? mint
       : hit(x, y, w, 34) ? mix(light, mint, 48)
                          : light);
  txt(x + 12, y + 8, sel ? ink : white, s);
}
void icon(int a, int x, int y) {
  U ink=0x152744,white=0xf6fcff;
  if(a==TERM){card(x,y,34,34,0x102039);txt(x+7,y+7,0x82f9d1,">_");return;}
  if(a==FILES){
    card(x,y,34,34,0x4079df);
    box(x+5,y+8,11,6,0xffd792);box(x+5,y+11,24,7,0xffbf57);
    glass(x+5,y+14,24,13,3,0xffda86,256);return;
  }
  card(x, y, 34, 34, accent[a]);
  if (a == HOME) {
    for (int i = 0; i < 4; i++)
      box(x + 8 + i % 2 * 10, y + 8 + i / 2 * 10, 8, 8, ink);
  } else if (a == NOTE) {
    for (int i = 0; i < 4; i++)
      box(x + 8, y + 8 + 5 * i, i == 3 ? 11 : 18, 2, ink);
  } else if (a == SET) {
    for (int i = 0; i < 3; i++) {
      box(x + 6, y + 9 + 7 * i, 22, 2, ink);
      box(x + 9 + 10 * (i % 2), y + 7 + 7 * i, 4, 6, ink);
    }
  } else if (a == CALC) {
    box(x + 7, y + 6, 20, 6, ink);
    for (int i = 0; i < 6; i++)
      box(x + 7 + i % 3 * 8, y + 15 + i / 3 * 8, 4, 4, ink);
  } else if (a == PAINT) {
    for (int i = 0; i < 17; i++)
      box(x + 8 + i, y + 22 - i, 4, 4, ink);
    glass(x + 5, y + 22, 8, 7, 3, 0xe64262, 256);
  } else if (a == VIEW) {
    glass(x + 20, y + 6, 7, 7, 3, ink, 256);
    for (int i = 0; i < 12; i++)
      box(x + 14 - i, y + 14 + i, i * 2 + 1, 1, ink);
    for (int i = 0; i < 7; i++)
      box(x + 23 - i, y + 19 + i, i * 2 + 1, 1, ink);
  } else if (a == GAMES) {
    card(x + 3, y + 9, 28, 17, ink);
    box(x + 7, y + 16, 9, 3, white);
    box(x + 10, y + 13, 3, 9, white);
    box(x + 21, y + 17, 3, 3, white);
    box(x + 25, y + 14, 3, 3, white);
  } else if (a == TIMER) {
    card(x + 6, y + 6, 22, 22, ink);
    box(x + 16, y + 10, 2, 9, white);
    box(x + 16, y + 17, 7, 2, white);
  } else
    txt(x + 8, y + 7, ink, ">_");
}
#ifdef APERTUM_LIVE
enum { liveMode = 1 };
#else
enum { liveMode = 0 };
#endif
#define COUNT 768
#define LINE 768
#define CAP 131072
char files[COUNT][CAP], names[64][20];
int total = 1, file, page, pos, ru;
char line[LINE], history[12][LINE], logbuf[LOG_ROWS][64];
int termRu, cursor, hist, indexh;
static char draft[LINE]; static int draftPos;
int lock, plen, firstlen, passlen;
char input[33], *error = ""; B first[33],pass[33]; U salt[4];
int elapsed, running, previous = -1;
int step(char *s, int i);
int back(char *s, int i);
void edit(char *, int *, int, int, char, int);
static char *clipName(char *s, int limit) {
  static char out[256];
  int i = 0;
  while (s[i] && limit-- > 0)
    i = step(s, i);
  if (!s[i])
    return s;
  for (int j = 0; j < 3; j++)
    i = back(s, i);
  memcpy(out, s, i);
  copy(out + i, "...");
  return out;
}
static int tailStart(char *s, int p, int cols) {
  while (p && cols-- > 0)
    p = back(s, p);
  return p;
}
void logline(char *s) {
  do {
    for (int i = 0; i < LOG_ROWS - 1; i++)
      copy(logbuf[i], logbuf[i + 1]);
    memmove(commandRow,commandRow+1,LOG_ROWS-1);commandRow[LOG_ROWS-1]=0;
    int n = 0;
    while (s[n] && n < 60)
      n = step(s, n);
    memcpy(logbuf[LOG_ROWS - 1], s, n);
    logbuf[LOG_ROWS - 1][n] = 0;
    s += n;
  } while (*s);
}
static void closeApp(int a);
#include "volume.h"

#include "fs.h"
#include "workspace.h"

#include "process.h"

static int showImage(int);
static void notify(char *);
#include "explorer.h"
#include "pictures.h"
#include "utilities.h"

#include "control.h"
void edit(char *, int *, int, int, char, int);
static const int quick[]={FILES,NOTE,SET,CALC,PAINT,VIEW};
#include "launcher.h"
#include "network.h"
#include "ac97.h"
static void toggleMenu(void);
#include "panel.h"
#include "screen.h"
#include "shell.h"
#include "netcmd.h"
#include "unix.h"
#include "completion.h"
void command() {
  if (!*line)
    return;
  for (int i = 11; i > 0; i--)
    copy(history[i], history[i - 1]);
  copy(history[0], line);
  hist = min(hist + 1, 12);
  indexh = -1;
  logline(line);commandRow[LOG_ROWS-1]=1;
  if (unixRun(line) || networkCommand(line)) {
    cursor = line[0] = 0;
    return;
  }
  if (eq(line, "calc"))
    openapp(CALC);
  else if (eq(line, "paint"))
    openapp(PAINT);
  else if (eq(line, "gallery"))
    openapp(VIEW);
  else if (eq(line, "games"))
    openapp(GAMES);
  else if (eq(line, "trash")) {
    trashView = 1;
    selection = 0;
    form = 0;
    pkgView = -1;
    listDir();
    openapp(FILES);
  } else if (eq(line, "sync"))
    logline(syncVolume() ? (liveMode ? "Saved to RAM" : bootTransport==DISK_SATA ? "Saved to SATA0" : "Saved to IDE") : "Disk error");
  else if (eq(line, "volume")) {
    logline(ioError ? "Disk error / volume unavailable" : liveMode ? "Live / AFS3 / RAM only" : bootTransport==DISK_SATA?"SATA0 / ICH9 AHCI / AFS3":"IDE0 / PIIX / AFS3");
    int used = 0, deleted = 0;
    for (int i = 0; i < COUNT; i++) {
      used += !!nodes[i].type;
      deleted += !!nodes[i].flags;
    }
    logline("Available entries (768 total):");
    logline(num(COUNT - used));
    logline("Trash items:");
    logline(num(deleted));
    logline("Committed generation:");
    logline(num(generation));
#ifndef APERTUM_LIVE
    if(bootTransport==DISK_SATA && mounted){
      char cap[64];copy(cap,"SATA0: ");copy(cap+length(cap),num(sataBlocks/2048));
      copy(cap+length(cap)," MiB / 256 MiB system layout");logline(cap);
    }
#endif
  } else if (eq(line, "help")) {
    logline("echo cat grep head tail sort uniq wc   | < > >>");
    logline("id  uname -a  cd ~  ls -a  cat /proc/meminfo");
    logline("net | net test | get URL | pkg online | pkg fetch ID");
    logline("volume sync trash calc paint gallery games F7: RU/EN");
    logline("ls  cat  new  files  settings  timer  clear");
    logline("info video mouse whoami  lock reboot shutdown gui help");
    logline("tasks  exit  logout  wait (Ctrl+C to cancel)");
    logline("mkdir cd pwd touch write append cp mv rm rmdir open");
    logline("pkg search | install | list | info | verify | remove");
    logline("run ID  ps  kill [-STOP|-CONT] PID  nice PID 1..4");
  } else if (eq(line, "new"))
    newfile();
  else if (eq(line, "files"))
    openapp(FILES);
  else if (eq(line, "settings"))
    openapp(SET);
  else if (eq(line, "timer"))
    openapp(TIMER);
  else if (eq(line, "gui"))
    openapp(HOME);
  else if (eq(line, "whoami"))
    logline("guest");
  else if(eq(line,"mouse")) {
    logline(tabBase?"USB tablet: QEMU 0627:0001 / PIIX3 UHCI":"USB tablet: inactive");
    logline(!mouseReady?"PS/2: no ACK":mouseBytes==4?"PS/2: wheel, 4-byte packets":"PS/2: standard, 3-byte packets");
    logline("Pointer X Y");
    char coords[24];copy(coords,num(mx));copy(coords+length(coords)," ");copy(coords+length(coords),num(my));logline(coords);
  }
  else if (eq(line,"video") || starts((B*)line,"video ")) {
    screenCommand(line);
  } else if (eq(line, "info")) {
    logline(vgaActive?"ApertumOS Unix / x86_64 / StdVGA":"ApertumOS Unix / x86_64 / GOP");
    logline("Free MiB at boot:");
    logline(num(ram / 256));
  } else if (eq(line, "lock"))
    lock = passlen ? 3 : 1;
  else if (eq(line, "reboot"))
    modal(RESTART);
  else if (eq(line, "shutdown"))
    modal(OFF);
  else if (eq(line, "logout"))
    modal(LOGOUT);
  else if (eq(line, "tasks"))
    modal(TASKS);
  else if (eq(line, "exit"))
    closeApp(TERM);
  else if (eq(line, "wait")) {
    waiting = 1;
    logline("Waiting for Ctrl+C ...");
  } else if (eq(line, "clear"))
    memset(logbuf, 0, sizeof logbuf);
  else
    shell(line);
  cursor = 0;
  line[0] = 0;
}
void init() {
  audioInit();
  mx = W * 5 / 6;
  my = H * 2 / 3;
  for (int i = 0; i < N; i++) {
    order[i] = i;
    win[i] = initialWindow(i);
  }
  copy(names[0], "welcome.txt");
  copy(files[0], "ApertumOS / Unix\n\nF2  Files     F3  Editor     F4  "
                 "Terminal\nF5  Settings  F6  Stopwatch  F10 Lock\n\nF7  RU / "
                 "EN in editor\nF11 Maximize  Esc Minimize   Tab "
                 "Switch\n\nFiles and settings are saved to disk.");
  calcInput('c');
  newGame(0);
#ifdef APERTUM_LIVE
  copy(files[0], "Live session. Files are in RAM only. Reboot clears all changes.");
#endif
  loadVolume();
  restoreScreen();
  if(safeBoot){solid=1;still=1;autoTheme=0;}

  if (!mounted) {
    file = 0;
    files[0][0] = 0;
    copy(nodes[0].name, "recovery.txt");
    nodes[0].type = TXT;
    nodes[0].parent = ROOT;
  }
  colors();
  accent[0] = mint;
  imports();
  unixInit();
  unixHome();
  seedPackages();
  listDir();
  landscape();
  syncVolume();
  logline("ApertumOS  /  Unix 0.7.0.3-prev");
  logline("guest   /home/guest    F2 Files   F5 Settings   help");
  logline("Try: cat notes.txt | sort | uniq -c");
  indexh = -1;
  notify(ioError     ? "Ошибка диска"
         : recovered ? "Восстановлен индекс AFS3"
                     : liveMode ? "Live   Файлы временные" : "Unix 0.7.0.3 prev готова к работе");
  openapp(FILES);
}
int step(char *s, int i) { return i + 1 + ((B)s[i] >= 192); }
int back(char *s, int i) { return i - 1 - ((B)s[i - 1] >= 128); }
void edit(char *s, int *where, int cap, int k, char c, int russian) {
  int p = *where, n = length(s), d = p;
  if (k == 75 && p)
    p = back(s, p);
  if (k == 77 && p < n)
    p = step(s, p);
  if (k == 71)
    p = 0;
  if (k == 79)
    p = n;
  if (k == 14 && p)
    p = back(s, p);
  if (k == 83 && p < n)
    d = step(s, p);
  if (k == 14 || k == 83) {
    for (int i = p; i <= n - d + p; i++)
      s[i] = s[i + d - p];
  } else if (c) {
    char *map =
        "qwertyuiop[]asdfghjkl;'zxcvbnm,.`QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>~";
    char *r =
        "йцукенгшщзхъфывапролджэячсмитьбюёЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЯЧСМИТЬБЮЁ";
    int j = 0;
    if (russian)
      while (map[j] && map[j] != c)
        j++;
    int l = russian && map[j] ? 2 : 1;
    if (n + l < cap) {
      for (int i = n; i >= p; i--)
        s[i + l] = s[i];
      if (l == 2) {
        s[p++] = r[j * 2];
        s[p++] = r[j * 2 + 1];
      } else
        s[p++] = c;
    }
  }
  *where = p;
}
#include "session.h"
void password(int k, char c) {
  if (k == 1 && lock != 3) {
    lock = plen = firstlen = 0;
    error = "";
    memset(input, 0, 33);
    memset(first, 0, 33);
    return;
  }
  if (!c && k != 14 && k != 28) {
    error = "Допустимы латиница, цифры и знаки клавиатуры EN.";
    return;
  }
  if (k == 14 && plen) {
    input[--plen] = 0;
    error = "";
  }
  if (c) {
    if (plen == 32) {
      error = "Максимум 32 символа";
      return;
    }
    input[plen++] = c;
    input[plen] = 0;
    error = "";
  }
  if (k != 28)
    return;
  if (plen < 8) {
    error = "Слишком короткий пароль. Нужно от 8 до 32 символов.";
    return;
  }
  error = "";
  int has_text = 0;
  for (int j = 0; j < plen; j++)
    if (input[j] != 32)
      has_text = 1;
  if (!has_text) {
    error = "Пароль не может состоять только из пробелов.";
    return;
  }
  if(lock==1) for(int i=0;i<4;i++)if(!(salt[i]=randomWord())){
    error="Нет RDRAND. Включите CPU host или нажмите Esc.";
    eraseSecret(input,33);plen=0;return;
  }
  B digest[32];
  derive(input,plen,digest);
  eraseSecret(input,33); plen=0;
  if(lock==1){memcpy(first,digest,32);lock=2;}
  else if(lock==2){
    if(sameSecret(first,digest)){
      memcpy(pass,digest,32);passlen=1;lock=3;eraseSecret(first,33);
    }else error="Пароли не совпадают. Повторите второй ввод.";
  }else if(sameSecret(pass,digest))lock=0;
  else error="Неверный пароль. Проверьте Shift и раскладку EN.";
  eraseSecret(digest,32);
}
void key(int k) {
  static int shift, ctrl, alt, super;
  if (k == 29 || k == 157) {
    ctrl = k == 29;
    return;
  }
  if (k == 56 || k == 184) {
    alt = k == 56;
    return;
  }
  if (k == 91 || k == 92 || k == 219 || k == 220) {
    super = k < 128;
    return;
  }
  if (k == 42 || k == 54 || k == 170 || k == 182) {
    shift = k < 128;
    return;
  }
  if (k >= 128)
    return;
  char *s = shift ? "__!@#$%^&*()_+__QWERTYUIOP{}__ASDFGHJKL:\"~_|ZXCVBNM<>?"
                  : "__1234567890-=__qwertyuiop[]__asdfghjkl;'#_\\zxcvbnm,./";
  char c = k == 57 ? ' '
           : ((k >= 2 && k <= 13) || (k >= 16 && k <= 27) ||
              (k >= 30 && k <= 41) || (k >= 43 && k <= 53))
               ? s[k]
               : 0;
  if (k == 41)
    c = shift ? '~' : 96;
  if (!lock && !dialog) {
    if (popup && k == 1) {
      popup = 0;
      return;
    }
    if (super && k == 49) {
      popup = popup == 2 ? 0 : 2;
      menu = 0;
      unread = 0;
      return;
    }
    popup = 0;
    if (k == 93) {
      context();
      return;
    }
  }
  if (!lock && (k == 66 || (ctrl && shift && k == 1)) &&
      (dialog == NONE || dialog == TASKS || dialog == POWER)) {
    modal(dialog == TASKS ? NONE : TASKS);
    return;
  }
  if (!lock && dialog) {
    handleDialog(k);
    return;
  }
  if (!lock && menu && !alt && !ctrl && !super && (k<59 || k==65 || k>=69)) {
    launcherKey(k,c);
    return;
  }
  if (lock) {
    password(k, c);
    return;
  }
  int a = front();

  if(ctrl && alt && (k==75 || k==77)){
    int next=(desk+(k==75?2:1))%3;
    changeDesk(next);
    notify(desk==0?"Рабочий стол 1":desk==1?"Рабочий стол 2":"Рабочий стол 3");return;
  }
  if(super && a>=0 && (k==75||k==77||k==72||k==80)){
    Window *t=&win[a]; t->full=k==72;
    if(k==80){Window orig=initialWindow(a);t->x=orig.x;t->y=orig.y;t->w=orig.w;t->h=orig.h;}
    if(k==75||k==77){t->w=max(640,W/2);t->h=workHeight;t->y=40;t->x=k==75?0:W-t->w;}
    return;
  }
  if ((ctrl && alt && k == 83) || k == 67) {
    modal(POWER);
    return;
  }
  if (alt && k == 62) {
    closeApp(a);
    return;
  }
  if (alt && k == 15) {
    for (int i = 0; i < N; i++)
      if (win[order[i]].active && owner[order[i]]==desk) {
        openapp(order[i]);
        break;
      }
    return;
  }
  if (super && k == 32) {
    menu = 0;
    if (!desktopMode)
      savedVisible = 0;
    for (int i = 0; i < N; i++) {
      if (!desktopMode) {
        savedVisible |= win[i].shown << i;
        win[i].shown = 0;
      } else
        win[i].shown = win[i].active && ((savedVisible >> i) & 1);
    }
    desktopMode ^= 1;
    return;
  }
  if (super && k == 38)
    k = 68;
  if (ctrl && k == 46 && a == TERM) {
    waiting = cursor = line[0] = 0;
    indexh = -1;
    logline("^C");
    return;
  }

  if (k >= 59 && k <= 64) {
    openapp(k - 59);
    return;
  }
  if (k == 88) {
    toggleMenu();
    return;
  }
  if (k == 68) {
    lock = passlen ? 3 : 1;
    menu = 0;
    return;
  }
  if (k == 15 && a==TERM && !waiting) {scrollback=0;completeWord();return;}
  if (k == 15) {
    for (int i = 0; i < N; i++)
      if (win[order[i]].shown) {
        openapp(order[i]);
        break;
      }
    return;
  }
  if (k == 1 && a == FILES && trashView && !form) {
    fileKey(14, 0);
    return;
  }
  if (k == 1 && a == FILES && form) {
    form = 0;
    return;
  }
  if (k == 1 && a == FILES && pkgView >= 0) {
    pkgView = -1;
    return;
  }
  if (k == 1 && a >= BUILTIN) {
    closeApp(a);
    return;
  }
  if (k == 1) {
    if (menu)
      menu = 0;
    else if (a >= 0)
      win[a].shown = 0;
    return;
  }
  if (k == 87 && a >= 0)
    win[a].full ^= 1;
  if (a == TERM) {
    if(k==73||k==81){scrollback=clamp(scrollback+(k==73?8:-8),0,LOG_ROWS-10);return;}
    scrollback=0;
    if(ctrl && k==38){memset(logbuf,0,sizeof logbuf);return;}
    if(ctrl && k==30){cursor=0;return;}
    if(ctrl && k==18){cursor=length(line);return;}
    if(ctrl && k==22){memmove(line,line+cursor,length(line+cursor)+1);cursor=0;return;}
    form = 0;
    pkgView = -1;
    if (waiting)
      return;
    if (k == 65)
      termRu ^= 1;
    if (k == 28)
      command();
    else if (k == 72 || k == 80) {
      if(indexh<0){copy(draft,line);draftPos=cursor;}
      indexh = clamp(indexh + (k == 72 ? 1 : -1), -1, hist - 1);
      copy(line, indexh < 0 ? draft : history[indexh]);
      cursor = indexh<0?draftPos:length(line);
    } else
      edit(line, &cursor, LINE, k, c, termRu);
  }
  if (a == NOTE) {
    if(unixReadOnly(file)&&(c || k==14 || k==28 || k==83))return;
    if (k == 65)
      ru ^= 1;
    if (c || k == 14 || k == 28 || k == 83)
      changed[file] = 1;
    edit(files[file], &pos, CAP, k, k == 28 ? '\n' : c, ru);
  }
  if (a == CALC) {
    if (k >= 71 && k <= 83)
      c = "789-456+1230."[k - 71];
    calcInput(k == 28 ? '=' : k == 14 ? '<' : k == 55 ? '*' : c);
  }
  if (a == PAINT) {
    if (c == 's')
      saveArt();
    if (c == 'z')
      undoPaint();
  }
  if (a == VIEW) {
    if (k == 75 || k == 77)
      nextPicture(k == 75 ? -1 : 1);
    if (c == '=' || c == '+')
      zoom = min(8, zoom * 2);
    if (c == '-')
      zoom = max(1, zoom / 2);
    if (c == 'w')
      panY -= 32;
    if (c == 's')
      panY += 32;
    if (c == 'a')
      panX -= 32;
    if (c == 'd')
      panX += 32;
  }
  if (a == GAMES) {
    int n = game.mode ? 5 : 4;
    if (c == 'r')
      newGame(game.mode);
    if (c == '1' || c == '2')
      newGame(c - '1');
    int move = k == 75 ? -1 : k == 77 ? 1 : k == 72 ? -n : k == 80 ? n : 0;
    game.focus = clamp(game.focus + move, 0, n * n - 1);
    if (k == 28 || c == ' ')
      play(game.focus);
  }
  if (a == TIMER && c == ' ')
    running ^= 1;
  if (a == FILES)
    fileKey(k, c);
  if (a >= BUILTIN)
    proc[a].key = c ? (B)c : 256 + k;
  if (a == SET && c >= '1' && c <= '5') settingsPage=c-'1';
}
void mouse(int x, int y, int buttons) {
  mx = clamp(mx + x * speed, 0, W - 1);
  my = clamp(my + y * speed, 0, H - 1);
  int b = buttons & 1, click = b && !(held & 1);
  int right = (buttons & 2) && !(held & 2);
  held = buttons;
  if (drawing) {
    if (!lock && !dialog && !menu && !popup && front() == PAINT) {
      stroke();
      if (b)
        return;
    }
    drawing = 0;
  }
  if (!b && !lock && !dialog) {
    // The final displacement can arrive in the button-up packet.
    if (drag >= 0) {
      win[drag].x=clamp(mx-dx,0,W-win[drag].w);
      win[drag].y=clamp(my-dy,40,dockY-win[drag].h);
    }
    if(sizing>=0){
      Window *t=&win[sizing];
      t->w=clamp(mx-t->x+dx,640,W-t->x);
      t->h=clamp(my-t->y+dy,420,dockY-t->y);
    }
    drag = sizing = -1;
  }
  if (lock || dialog) {
    drag = sizing = -1;
    popup = 0;
    if (lock)
      return;
  }
  if(right && !dialog && !b && !menu && front()==FILES && !form && pkgView<0){
    Window t=win[FILES];int w=t.full?W:t.w,h=t.full?workHeight:t.h;
    int u=(t.full?0:t.x)+28+(w-640)/2+(w>=800?80:0);
    int v=(t.full?40:t.y)+66+(h-420)/2;
    for(int i=0;i<8 && page*8+i<items;i++)
      if(hit(u,v+48+35*i,570,33)){
        selection=page*8+i;
        formIndex=focusList[selection];form=5;popup=0;return;
      }
  }
  if (right && !dialog && !b && my >= 40 && my < dockY) {
    for (int i = 0; i < N; i++) {
      Window t = win[i];
      if (t.shown && (t.full || hit(t.x, t.y, t.w, t.h)))
        return;
    }
    context();
    return;
  }
  if(!dialog && click && panelClick()) return;
  if (!dialog && click && popup == 3) {
    networkPanel(1);
    return;
  }
  if (!dialog && click && shellClick())
    return;
  if (sizing >= 0) {
    Window *t = &win[sizing];
    t->w = clamp(mx - t->x + dx, 640, W - t->x);
    t->h = clamp(my - t->y + dy, 420, dockY - t->y);
    return;
  }
  if (click && (dialog == TASKS || dialog == POWER) &&
      (my >= dockY || !hit(midX + (dialog == TASKS ? 163 : 263), midY + 144,
                           dialog == TASKS ? 698 : 498, 475))) {
    modal(NONE);
    return;
  }
  if (dialog) {
    if (click)
      dialogClick();
    return;
  }
  if (drag >= 0) {
    win[drag].x = clamp(mx - dx, 0, W - win[drag].w);
    win[drag].y = clamp(my - dy, 40, dockY - win[drag].h);
  }
  if (!click)
    return;
  if (menu) {launcherClick(); return;}
  for (int j = N - 1; j >= 0; j--) {
    int a = order[j];
    Window *t = win + a;
    if (!t->shown)
      continue;
    int u = t->full ? 0 : t->x, v = t->full ? 40 : t->y, w = t->full ? W : t->w,
        h = t->full ? workHeight : t->h;
    if (!hit(u, v, w, h))
      continue;
    openapp(a);
    if (!t->full && hit(u + w - 22, v + h - 22, 22, 22)) {
      sizing = a;
      dx = u + w - mx;
      dy = v + h - my;
      return;
    }
    if (my < v + 46) {
      if (mx >= u + w - 42)
        closeApp(a);
      else if (mx >= u + w - 84)
        t->full ^= 1;
      else if (mx >= u + w - 126)
        t->shown = 0;
      else if (!t->full) {
        drag = a;
        dx = mx - u;
        dy = my - v;
      }
      return;
    }
    u += 28;
    v += 66;
    if (a != NOTE && a != TERM) {
      u += (w - 640) / 2;
      v += (h - 420) / 2;
    }
    if(a==TERM && !waiting){
      int rowY=v+274+(min(LOG_ROWS,10+(h-420)/26)-10)*26;
      if(hit(u+70,rowY,w-110,22)){
        int start=tailStart(line,cursor,min(105,(w-150)/9));
        int steps=max(0,(mx-u-74+4)/9);
        cursor=start;
        while(steps--&&line[cursor])cursor=step(line,cursor);
      }
    }
    if(a==NOTE && hit(u,v+36,w-70,(13+(h-420)/21)*21)){
      char *s=files[file];int cols=(w-80)/9,rows=13+(h-420)/21;
      int r=0,c=0;
      for(int p=0;p<pos;p=step(s,p))if(s[p]==10||++c==cols){r++;c=0;}
      int row=max(0,r-rows+1)+(my-v-36)/21,col=clamp((mx-u+4)/9,0,cols-1);
      r=c=pos=0;
      while(s[pos] && (r<row || (r==row&&c<col&&s[pos]!=10))){
        if(s[pos]==10||++c==cols){r++;c=0;}
        pos=step(s,pos);
      }
    }
    if (a == CALC)
      calculator(u, v, 1);
    if (a == PAINT)
      paint(u, v, 1);
    if (a == VIEW)
      viewer(u, v, 1);
    if (a == GAMES)
      games(u, v, 1);
    if (a == HOME) {
      if (hit(u,v+282,175,34)){details^=1;return;}
      if (!details) {
        for(int i=0;i<6;i++) if(hit(u+196*(i%3),v+102+79*(i/3),184,66)) openapp(quick[i]);
        if(hit(u+390,v+282,186,34)) toggleMenu();
      }
    }
    if (a == FILES) {
      if(w>=800 && !form && pkgView<0){if(mx<u+80){placesPanel(u-80,v,1);return;} u+=80;}
      fileClick(u,v);
    }
    if (a == SET)
      settingsClick(u, v);
    if (a == TIMER) {
      if (hit(u, v + 130, 145, 34))
        running ^= 1;
      if (hit(u + 160, v + 130, 145, 34))
        elapsed = running = 0;
    }
    return;
  }
}
static void mouseWheel(int n) {
  if(lock || dialog || held || popup) return;
  if(menu){
    int count=results(launchList);
    if(count)choice=clamp(choice+3*n,0,count-1);
    return;
  }
  for(int j=N-1;j>=0;j--){
    int a=order[j]; Window t=win[a];
    if(!t.shown || !hit(t.full?0:t.x,t.full?40:t.y,t.full?W:t.w,t.full?workHeight:t.h)) continue;
    if(a==FILES && !form && pkgView<0){selection+=n;listDir();}
    if(a==TERM) scrollback=clamp(scrollback-3*n,0,LOG_ROWS-min(LOG_ROWS,10+((t.full?workHeight:t.h)-420)/26));
    if(a==VIEW)zoom=clamp(n>0?zoom/2:zoom*2,1,8);
    return;
  }
}
void editor(int x, int y, int cols, int rows) {
  char *s = files[file];
  int row = 0, col = 0, cr = 0, cc = 0;
  for (int p = 0; p < pos; p = step(s, p)) {
    if (s[p] == '\n' || ++cc == cols) {
      cr++;
      cc = 0;
    }
  }
  int start = max(0, cr - rows + 1);
  for (int p = 0; s[p];) {
    int q = step(s, p);
    char ch[] = {s[p], q - p == 2 ? s[p + 1] : 0, 0};
    if (*ch != '\n' && row >= start && row < start + rows)
      txt(x + col * 9, y + (row - start) * 21, white, ch);
    if (*ch == '\n' || ++col == cols) {
      row++;
      col = 0;
    }
    p = q;
  }
  box(x + cc * 9, y + (cr - start) * 21, 2, 18, mint);
}
#include "windows.h"
void draw(int h, int m, int s, int moving) {
  if(autoTheme && palette!=(h<7||h>=19)){setPalette(h<7||h>=19);moving=0;}
  static int cached = -1, lowerCount;
  static Window old;
  int topWindow = drag >= 0 ? drag : sizing;
  if (lock || menu || dialog || popup || topWindow != front())
    topWindow = -1;
  int reuse = moving && topWindow >= 0 && cached == topWindow;
  int l = 0, r = W, t = 0, b = H;
  recording = 1;
  regionCount = reuse ? lowerCount : 0;
  if (reuse) {
    Window now = win[topWindow];
    l = max(0, min(old.x, now.x) - 24);
    r = min(W, max(old.x + old.w, now.x + now.w) + 24);
    t = max(0, min(old.y, now.y) - 24);
    b = min(H, max(old.y + old.h, now.y + now.h) + 24);
    // Restore the window footprint and translucent panels before blending.
    for (int y = 0; y < H; y++) {
      int panelRow = y < 40 || y >= dockY - 64;
      if (!panelRow && (y < t || y >= b))
        continue;
      int start = panelRow ? 0 : l;
      copyPixels(buf[y] + start, underWindow + y * W + start,
                 panelRow ? W : r - l);
    }
    window(topWindow);
    goto panels;
  }
  cached = -1;
  if (running && previous >= 0)
    elapsed += (s + 60 - previous) % 60;
  if (previous >= 0)
    uptime += (s + 60 - previous) % 60;
  previous = s;
  static char time[] = "00:00:00";
  time2(time, h);
  time2(time + 3, m);
  time2(time + 6, s);
  static int diskError;
  static char *lastNotice;
  if (ioError != diskError) {
    diskError = ioError;
    notify(ioError ? "Ошибка диска" : "Диск снова доступен");
  }
  if (notice != lastNotice) {
    lastNotice = notice;
    if (notice && *notice)
      notify(notice);
  }
  copyPixels(buf[0], wall, surfaceBytes / 4);
  if (lock) {
    card(midX + 202, midY + 204, 620, 340, ink);
    text(midX + 232, midY + 238, white,
         lock == 1   ? "Новый пароль"
         : lock == 2 ? "Повторите пароль"
                     : "Сеанс заблокирован",
         2);
    txt(midX + 232, midY + 299, muted,
        "EN    8-32 символа ASCII    Enter для подтверждения");
    card(midX + 232, midY + 342, 556, 46, light);
    for (int i = 0; i < plen; i++)
      txt(midX + 248 + i * 11, midY + 356, white, "*");
    txt(midX + 742, midY + 356, mint, num(plen));
    txt(midX + 232, midY + 412, palette?0xffac99:0xb22445, error);
    txt(midX + 232, midY + 460, muted,
        "Пароль действует до завершения сеанса.");
    if (lock != 3)
      txt(midX + 232, midY + 492, mint, "Esc   Отмена");
  } else {
    /* clean desktop */
    for (int i = 0; i < N; i++)
      if (win[order[i]].shown) {
        if (order[i] == topWindow) {
          cached = topWindow;
          lowerCount = regionCount;
          copyPixels(underWindow, buf[0], surfaceBytes / 4);
        }
        window(order[i]);
      }
  panels:
    if (topWindow >= 0)
      old = win[topWindow];
    drawPanel(time);
    if(menu) drawLauncher();
    drawShell();
    if (popup == 3)
      networkPanel(0);
    if (dialog)
      drawDialog();
  }
  recording = 0;
  presentDisplay(l, t, r, b);
  if (reuse) {
    presentDisplay(0, 0, W, 40);
    presentDisplay(0, dockY - 64, W, H);
  }
  pointerFrame();
}
