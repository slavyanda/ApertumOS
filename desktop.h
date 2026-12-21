static int rtc(int);
enum {
  W = 1024,
  H = 768,
  white = 0xf5f6ff,
  muted = 0xb3bdd7,
  mint = 0x75edcf,
  ink = 0x101729,
  panel = 0x1b253e,
  light = 0x303e5a
};
static U wall[H][W], buf[H][W];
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
void card(int x, int y, int w, int h, U c) {
  box(x + 6, y, w - 12, h, c);
  box(x + 3, y + 1, w - 6, h - 2, c);
  box(x + 1, y + 3, w - 2, h - 6, c);
  box(x, y + 6, w, h - 12, c);
}
int theme;
U seed = 139;
U rnd() {
  seed = seed * 1664525 + 1013904223;
  return seed >> 16;
}
void landscape() {
  U sky[] = {0x182350, 0x092e47, 0x271842},
    haze[] = {0xaf77ab, 0x439594, 0xb05d89},
    sun[] = {0xffbb91, 0xacebc9, 0xff945d};
  seed = 139;
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      U c = y < 260 ? mix(sky[theme], haze[theme], y)
                    : mix(haze[theme], sun[theme], (y - 260) * 2);
      int d = (x - 795) * (x - 795) + (y - 284) * (y - 284);
      c = mix(c, 0xffdfaa, 130 - d / 220);
      if (d < 4900)
        c = 0xffebc3;
      if (y < 210 && rnd() % 970 == 0)
        c = white;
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
      int *p = peaks[k] + x / 114;
      noise = clamp(noise + (int)(rnd() % 5) - 2, -8, 8);
      int top = p[0] + (p[1] - p[0]) * (x % 114) / 114 + noise;
      U col = mix(0x101631, haze[theme], 174 - k * 40);
      for (int y = top; y < H; y++)
        buf[y][x] = mix(col, sky[theme], (y - top) / 2);
      if (k >= 3 && rnd() % 6 == 0) {
        int h = 6 + rnd() % (k == 4 ? 68 : 22);
        for (int j = 0; j < h; j++) {
          int r = j / 6 * (4 + j % 5) / 8;
          box(x - r, top - h + j, 2 * r + 1, 1, col);
        }
      }
    }
  }
  memcpy(wall, buf, sizeof buf);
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
    if (a < 0 || a >= 320)
      a = '?';
    for (int j = 0; j < 18; j++)
      for (int i = 0; i < 10; i++) {
        int t = glyph[a][j * 10 + i];
        if (!t)
          continue;
        int u = x + i * scale, v = y + j * scale;
        if ((U)u < W && (U)v < H)
          box(u, v, scale, scale, mix(buf[v][u], c, t));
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
enum { HOME, FILES, NOTE, TERM, SET, TIMER, BUILTIN, N = 10 };
char *title[] = {"Обзор",      "Файлы", "Блокнот", "Терминал", "Настройки",
                 "Секундомер", "A1",    "A1",      "A1",       "A1"};
U accent[] = {mint,     0xffc674, 0xaab8ff, 0x80dafb, 0xf2a4d5,
              0xbde78b, mint,     0xffcb98, 0xffadc8, 0xacebff};
typedef struct {
  int x, y, shown, full, active;
} Window;
Window win[N];
int order[N], mx = 850, my = 510, held, drag = -1, dx, dy, menu, speed = 1;
int front() {
  for (int i = N - 1; i >= 0; i--)
    if (win[order[i]].shown)
      return order[i];
  return -1;
}
int desktopMode, uptime, started[N];
void openapp(int a) {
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
  win[a].shown = 1;
  menu = 0;
}
int hit(int x, int y, int w, int h) {
  return mx >= x && mx < x + w && my >= y && my < y + h;
}
void button(int x, int y, int w, char *s, int sel) {
  card(x, y, w, 34, sel ? mint : hit(x, y, w, 34) ? 0x465575 : light);
  txt(x + 12, y + 8, sel ? ink : white, s);
}
void icon(int a, int x, int y) {
  card(x, y, 34, 34, accent[a]);
  if (a == FILES) {
    box(x + 6, y + 12, 22, 15, ink);
    box(x + 6, y + 9, 9, 4, ink);
  } else if (a == HOME) {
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
  } else if (a == TIMER) {
    card(x + 6, y + 6, 22, 22, ink);
    box(x + 16, y + 10, 2, 9, white);
    box(x + 16, y + 17, 7, 2, white);
  } else
    txt(x + 8, y + 7, ink, ">_");
}
#define COUNT 256
#define CAP 65536
char files[COUNT][CAP], names[64][20];
int total = 1, file, page, pos, ru;
char line[61], history[12][61], logbuf[10][64];
int cursor, hist, indexh;
int lock, plen, firstlen, passlen;
char input[33], first[33], pass[33], *error = "";
int elapsed, running, previous = -1;
void logline(char *s) {
  for (int i = 0; i < 9; i++)
    copy(logbuf[i], logbuf[i + 1]);
  copy(logbuf[9], s);
}
static void closeApp(int a);
#include "volume.h"

#include "fs.h"

#include "process.h"

#include "explorer.h"

#include "control.h"
void command() {
  if (!*line)
    return;
  for (int i = 11; i > 0; i--)
    copy(history[i], history[i - 1]);
  copy(history[0], line);
  hist = min(hist + 1, 12);
  indexh = -1;
  logline(line);
  if (eq(line, "sync"))
    logline(syncVolume() ? "Saved to IDE" : "Disk error");
  else if (eq(line, "volume")) {
    logline(ioError ? "IDE ERROR" : "Apertum Data / IDE 0 / 64 MiB");
    logline("Committed generation:");
    logline(num(generation));
  } else if (eq(line, "help")) {
    logline("volume  sync");
    logline("ls  cat  new  files  settings  timer  clear");
    logline("info  whoami  lock reboot shutdown gui help");
    logline("tasks  exit  logout  wait (Ctrl+C to cancel)");
    logline("mkdir cd pwd touch write append cp mv rm rmdir open");
    logline("pkg search | install | list | info | verify | remove");
    logline("run ID   ps   kill PID   nice PID 1..4");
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
    logline("local");
  else if (eq(line, "info")) {
    logline("Apertum Horizon / x86_64 / GOP / PS2");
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
  for (int i = 0; i < N; i++) {
    order[i] = i;
    win[i] = (Window){130 + 41 * i, 124 + 26 * i, 0, 0};
  }
  copy(names[0], "welcome.txt");
  copy(files[0], "Apertum OS / Horizon\n\nF2  Files     F3  Editor     F4  "
                 "Terminal\nF5  Settings  F6  Stopwatch  F10 Lock\n\nF7  RU / "
                 "EN in editor\nF11 Maximize  Esc Minimize   Tab "
                 "Switch\n\nFiles and settings are saved to disk.");
  loadVolume();
  if (!mounted) {
    file = 0;
    files[0][0] = 0;
    copy(nodes[0].name, "recovery.txt");
    nodes[0].type = TXT;
    nodes[0].parent = ROOT;
  }
  imports();
  listDir();
  landscape();
  syncVolume();
  logline("Apertum shell 0.5.0   |   help");
  indexh = -1;
  openapp(HOME);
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
    char *map = "qwertyuiop[]asdfghjkl;'zxcvbnm,.";
    char *r = "йцукенгшщзхъфывапролджэячсмитьбю";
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
  if (lock == 1) {
    copy(first, input);
    firstlen = plen;
    lock = 2;
  } else if (lock == 2) {
    if (eq(first, input)) {
      copy(pass, first);
      passlen = firstlen;
      lock = 3;
      memset(first, 0, 33);
    } else
      error = "Пароли не совпадают. Повторите второй ввод.";
  } else if (eq(input, pass))
    lock = 0;
  else
    error = "Неверный пароль. Проверьте Shift и раскладку EN.";
  plen = 0;
  memset(input, 0, 33);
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
  if (!lock && (k == 66 || (ctrl && shift && k == 1)) &&
      (dialog == NONE || dialog == TASKS || dialog == POWER)) {
    modal(dialog == TASKS ? NONE : TASKS);
    return;
  }
  if (!lock && dialog) {
    handleDialog(k);
    return;
  }
  if (!lock && menu && k != 1 && k != 68 && k != 88) {
    menu = 0;
    if (k >= 2 && k <= 7) {
      openapp(k - 2);
      return;
    }
  }
  if (lock) {
    password(k, c);
    return;
  }
  int a = front();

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
      if (win[order[i]].active) {
        openapp(order[i]);
        break;
      }
    return;
  }
  if (super && k == 32) {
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
    menu ^= 1;
    return;
  }
  if (k == 68) {
    lock = passlen ? 3 : 1;
    menu = 0;
    return;
  }
  if (k == 15) {
    for (int i = 0; i < N; i++)
      if (win[order[i]].shown) {
        openapp(order[i]);
        break;
      }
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
    form = 0;
    pkgView = -1;
    if (waiting)
      return;
    if (k == 28)
      command();
    else if (k == 72 || k == 80) {
      indexh = clamp(indexh + (k == 72 ? 1 : -1), -1, hist - 1);
      copy(line, indexh < 0 ? "" : history[indexh]);
      cursor = length(line);
    } else
      edit(line, &cursor, 61, k, c, 0);
  }
  if (a == NOTE) {
    if (k == 65)
      ru ^= 1;
    if (c || k == 14 || k == 28 || k == 83)
      changed[file] = 1;
    edit(files[file], &pos, CAP, k, k == 28 ? '\n' : c, ru);
  }
  if (a == TIMER && c == ' ')
    running ^= 1;
  if (a == FILES)
    fileKey(k, c);
  if (a >= BUILTIN)
    proc[a].key = c ? (B)c : 256 + k;
  if (a == SET && c == 't') {
    theme = (theme + 1) % 3;
    landscape();
  }
}
void mouse(int x, int y, int b) {
  mx = clamp(mx + x * speed, 0, W - 1);
  my = clamp(my + y * speed, 0, H - 1);
  int click = b && !held;
  held = b;
  if (!b)
    drag = -1;
  if (lock) {
    drag = -1;
    return;
  }
  if (click && (dialog == TASKS || dialog == POWER) &&
      (my >= 696 || !hit(dialog == TASKS ? 163 : 263, 144,
                         dialog == TASKS ? 698 : 498, 475))) {
    int previousDialog = dialog;
    modal(NONE);
    if ((previousDialog == TASKS && hit(155, 710, 150, 34)) ||
        (previousDialog == POWER && hit(800, 710, 190, 40)))
      return;
    if (my < 696 && my >= 40) {
      int a = front();
      if (a < 0)
        return;
      Window t = win[a];
      if (!hit(t.full ? 0 : t.x, t.full ? 40 : t.y, t.full ? 1024 : 640, 46))
        return;
    }
  }
  if (dialog) {
    if (click)
      dialogClick();
    return;
  }
  if (drag >= 0) {
    win[drag].x = clamp(mx - dx, 0, 384);
    win[drag].y = clamp(my - dy, 40, 276);
  }
  if (!click)
    return;
  if (hit(155, 710, 150, 34)) {
    modal(TASKS);
    return;
  }
  if (hit(800, 710, 190, 40)) {
    modal(POWER);
    return;
  }
  if (hit(23, 713, 118, 36)) {
    menu ^= 1;
    return;
  }
  for (int i = 0; i < N; i++)
    if ((i < BUILTIN || win[i].active) && hit(311 + 48 * i, 696, 48, 64)) {
      menu = 0;
      desktopMode = 0;
      if (win[i].shown)
        win[i].shown = 0;
      else
        openapp(i);
      return;
    }
  if (menu) {
    menu = 0;
    if (hit(282, 310, 284, 34)) {
      form = 0;
      pkgView = -1;
      enterDir(INBOX);
      openapp(FILES);
      return;
    }
    if (hit(282, 354, 284, 34)) {
      form = 0;
      pkgView = -1;
      enterDir(APPS);
      openapp(FILES);
      return;
    }
    for (int q = 0; q < 6; q++)
      if (hit(282, 402 + q * 44, 284, 34)) {
        int j = pkgAt(APPS, q);
        if (j >= 0 && !spawn(j)) {
          enterDir(APPS);
          openapp(FILES);
        }
        return;
      }
    for (int i = 0; i < BUILTIN; i++)
      if (hit(30, 346 + 46 * i, 230, 44)) {
        openapp(i);
        return;
      }
    if (hit(32, 632, 220, 36))
      modal(POWER);
    return;
  }
  for (int j = N - 1; j >= 0; j--) {
    int a = order[j];
    Window *t = win + a;
    if (!t->shown)
      continue;
    int u = t->full ? 0 : t->x, v = t->full ? 40 : t->y,
        w = t->full ? 1024 : 640, h = t->full ? 656 : 420;
    if (!hit(u, v, w, h))
      continue;
    openapp(a);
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
    if (a == HOME)
      for (int i = 0; i < 3; i++)
        if (hit(u + 196 * i, v + 242, 184, 48))
          openapp(i + 1);
    if (a == FILES)
      fileClick(u, v);
    if (a == SET) {
      for (int i = 0; i < 3; i++)
        if (hit(u + i * 190, v + 36, 176, 34)) {
          theme = i;
          landscape();
        }
      if (hit(u, v + 128, 180, 34))
        speed = 3 - speed;
      if (hit(u, v + 220, 240, 34))
        lock = passlen ? 3 : 1;
    }
    if (a == TIMER) {
      if (hit(u, v + 130, 145, 34))
        running ^= 1;
      if (hit(u + 160, v + 130, 145, 34))
        elapsed = running = 0;
    }
    return;
  }
}
void editor(int x, int y) {
  char *s = files[file];
  int row = 0, col = 0, cr = 0, cc = 0;
  for (int p = 0; p < pos; p = step(s, p)) {
    if (s[p] == '\n' || ++cc == 62) {
      cr++;
      cc = 0;
    }
  }
  int start = max(0, cr - 12);
  for (int p = 0; s[p];) {
    int q = step(s, p);
    char ch[] = {s[p], q - p == 2 ? s[p + 1] : 0, 0};
    if (*ch != '\n' && row >= start && row < start + 13)
      txt(x + col * 9, y + (row - start) * 21, white, ch);
    if (*ch == '\n' || ++col == 62) {
      row++;
      col = 0;
    }
    p = q;
  }
  box(x + cc * 9, y + (cr - start) * 21, 2, 18, mint);
}
void window(int a) {
  Window t = win[a];
  int x = t.full ? 0 : t.x, y = t.full ? 40 : t.y, w = t.full ? W : 640,
      h = t.full ? 656 : 420;
  card(x, y + 5, w, h, ink);
  card(x, y, w, h, panel);
  card(x, y, w, 46, a == front() ? light : ink);
  icon(a, x + 8, y + 6);
  txt(x + 56, y + 14, white, title[a]);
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
  x += 28;
  y += 66;
  if (a == HOME) {
    txt(x, y, mint, "APERTUM OS    /    0.5.0 DEV    /    DISK");
    text(x, y + 35, white, "Добро пожаловать", 2);
    txt(x, y + 88, muted, "Меню > Установить из inbox    /    F2  Файлы");
    card(x, y + 129, 576, 86, ink);
    txt(x + 18, y + 147, muted, "Ядро");
    txt(x + 18, y + 174, white, "x86_64");
    txt(x + 166, y + 147, muted, "Свободно при старте");
    txt(txt(x + 166, y + 174, white, num(ram / 256)), y + 174, white, " МиБ");
    txt(x + 401, y + 147, muted, "Видеорежим");
    txt(x + 401, y + 174, white, "1024 x 768");
    for (int i = 0; i < 3; i++) {
      int u = x + 196 * i;
      card(u, y + 242, 184, 48, hit(u, y + 242, 184, 48) ? light : ink);
      icon(i + 1, u + 7, y + 249);
      txt(u + 52, y + 257, white, title[i + 1]);
    }
    txt(x, y + 312, ioError ? 0xff9880 : mint,
        ioError     ? "Ошибка диска. Данные не сохранены."
        : recovered ? "Данные восстановлены из резервной копии."
                    : "Файлы и настройки сохраняются на диск.");
  }
  if (a == FILES) {
    explorer(x, y);
    if (pkgView < 0 && !form)
      txt(x, y + 336, muted,
          *notice
              ? notice
              : "M   Папка    R   Имя    Del   Удалить    Backspace   Вверх");
  }
  if (a >= BUILTIN)
    processWindow(a, x, y);
  if (a == NOTE) {
    txt(x, y, mint, nodes[file].name);
    txt(x + 284, y, muted, "F7   RU / EN");
    txt(x + 510, y, white, ru ? "RU" : "EN");
    editor(x, y + 36);
    txt(txt(x, y + 318, muted, num(length(files[file]))), y + 318, muted,
        ioError ? " / 65535 байт    Ошибка записи"
                : " / 65535 байт    Сохранено на диск");
  }
  if (a == TERM) {
    card(x - 10, y - 6, w - 36, h - 74, ink);
    for (int i = 0; i < 10; i++)
      txt(x, y + i * 26, white, logbuf[i]);
    txt(x, y + 274, mint, "$");
    txt(x + 20, y + 274, white, line);
    box(x + 20 + 9 * cursor, y + 274, 2, 18, mint);
    txt(x, y + 314, muted,
        "EN    Вверх / вниз - история    Home / End - курсор");
  }
  if (a == SET) {
    txt(x, y, white, "Обои рабочего стола    [T]");
    char *themes[] = {"Закат", "Лагуна", "Янтарь"};
    for (int i = 0; i < 3; i++)
      button(x + i * 190, y + 36, 176, themes[i], theme == i);
    txt(x, y + 98, white, "Скорость мыши PS/2");
    button(x, y + 128, 180, speed == 1 ? "Обычная" : "Быстрая", 0);
    txt(x, y + 190, white, "Блокировка до перезагрузки");
    button(x, y + 220, 240, passlen ? "Заблокировать" : "Задать пароль", 0);
    txt(x, y + 290, muted,
        "F1-F6  Приложения    F10  Блокировка    F11  Размер");
  }
  if (a == TIMER) {
    text(x, y + 42, mint, num(elapsed), 3);
    txt(x, y + 99, white, "Секунд");
    button(x, y + 130, 145, running ? "Пауза" : "Старт", 1);
    button(x + 160, y + 130, 145, "Сброс", 0);
    txt(x, y + 204, muted, "Секундомер работает и в свёрнутом окне.");
  }
}
void draw(int h, int m, int s) {
  if (running && previous >= 0)
    elapsed += (s + 60 - previous) % 60;
  if (previous >= 0)
    uptime += (s + 60 - previous) % 60;
  previous = s;
  char time[] = "00:00:00";
  time2(time, h);
  time2(time + 3, m);
  time2(time + 6, s);
  memcpy(buf, wall, sizeof buf);
  box(0, 0, W, 40, ink);
  txt(24, 11, mint, "A P E R T U M");
  txt(178, 11, white, "Horizon  0.5.0");
  txt(715, 11, ioError ? 0xff9080 : mint,
      ioError ? "ОШИБКА ДИСКА" : "IDE   /   СОХРАНЕНО");
  txt(930, 11, white, time);
  if (lock) {
    card(202, 204, 620, 340, ink);
    text(232, 238, white,
         lock == 1   ? "Новый пароль"
         : lock == 2 ? "Повторите пароль"
                     : "Сеанс заблокирован",
         2);
    txt(232, 299, muted, "EN    8-32 символа ASCII    Enter для подтверждения");
    card(232, 342, 556, 46, light);
    for (int i = 0; i < plen; i++)
      txt(248 + i * 11, 356, white, "*");
    txt(742, 356, mint, num(plen));
    txt(232, 412, 0xffac99, error);
    txt(232, 460, muted, "Только тестовый пароль. Хранится в памяти открыто.");
    if (lock != 3)
      txt(232, 492, mint, "Esc   Отмена");
  } else {
    for (int i = 0; i < N; i++)
      if (win[order[i]].shown)
        window(order[i]);
    card(12, 696, 1000, 64, ink);
    button(23, 713, 118, "Меню  F12", menu);
    for (int i = 0; i < N; i++) {
      if (i >= BUILTIN && !win[i].active)
        continue;
      int u = 314 + 48 * i;
      if (win[i].shown || hit(u - 3, 696, 48, 64))
        card(u, 704, 43, 48, light);
      icon(i, u + 5, 710);
      if (win[i].active)
        box(u + 11, 748, 20, 3, win[i].shown ? mint : muted);
      if (hit(u - 3, 696, 48, 64)) {
        card(u - 30, 655, 120, 32, ink);
        txt(u - 19, 662, white,
            win[i].shown    ? "Свернуть"
            : win[i].active ? "Вернуть"
                            : title[i]);
      }
    }
    button(155, 710, 150, "F8   Задачи", 0);
    button(800, 710, 190, "F9   Питание", 0);
    if (menu) {
      card(14, 289, 568, 397, ink);
      button(282, 310, 284, "Установить из inbox", 1);
      button(282, 354, 284, "Мои приложения", 0);
      for (int q = 0; q < 6; q++) {
        int j = pkgAt(APPS, q);
        if (j >= 0)
          button(282, 402 + 44 * q, 284, nodes[j].name, 0);
      }
      txt(37, 311, mint, "ПРИЛОЖЕНИЯ");
      for (int i = 0; i < BUILTIN; i++) {
        icon(i, 36, 350 + i * 46);
        txt(84, 358 + i * 46, white, title[i]);
        txt(223, 358 + i * 46, muted, num(i + 1));
      }
      button(32, 632, 220, "Система и питание", 0);
    }
    if (dialog)
      drawDialog();
    for (int j = 0; j < 21; j++)
      for (int i = 0; i <= j * 2 / 3; i++)
        if (j < 15 || i < 6)
          dot(mx + i, my + j, i && i < j * 2 / 3 && j < 19 ? white : ink);
  }
  for (int j = 0; j < H; j++)
    for (int i = 0; i < W; i++) {
      U c = buf[j][i];
      video[j * pitch + i] =
          swapRGB ? ((c >> 16) | (c & 65280) | ((c & 255) << 16)) : c;
    }
}
