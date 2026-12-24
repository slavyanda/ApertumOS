#include "native_version.h"
static int rtc(int);
// Shared geometry for drawing and hit testing.
#define midX ((W - 1024) / 2)
#define midY ((H - 768) / 2)
#define dockY (H - 56)
#define workHeight dockY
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
#include "desktop_art.h"
void landscape() {
  U sky[] = {0x397aa9, 0x092e47, 0x271842},
    haze[] = {0xb6d5e0, 0x439594, 0xb05d89},
    sun[] = {0xffdebc, 0xacebc9, 0xff945d};
  seed = 139;
  if (!theme || background) {
    if (!background)
      waveWallpaper();
    else if (background == 1)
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
      int sx = (x - W * 795 / 1024) * 768 / H;
      int d = sx * sx + (sy - 284) * (sy - 284);
      c = mix(c, 0xffdfaa, 130 - d / 220);
      if (d < 4900)
        c = 0xffebc3;
      if (sy < 210 && rnd() % 970 == 0)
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
      int sx = x * 1024 / W;
      int *p = peaks[k] + sx / 114;
      noise = clamp(noise + (int)(rnd() % 5) - 2, -8, 8);
      int top = (p[0] + (p[1] - p[0]) * (sx % 114) / 114) * H / 768 + noise;
      U col = mix(0x062b43, haze[theme], 174 - k * 40);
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
#include "interface_text.h"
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
  BROWSER,
  BUILTIN,
  A1_END = BUILTIN + 4, APP_END = A1_END + NATIVE_BATCH
};
char *title[APP_END] = {"Обзор",     "Файлы",      "Блокнот",     "Терминал",
                  "Настройки", "Секундомер", "Калькулятор", "Paint",
                  "Галерея",   "Игры",       "Браузер",     "A1",
                  "A1",        "A1",         "A1", "Native", "Native", "Native", "Native",
                  "Native",    "Native",     "Native",     "Native",
                  "Native",    "Native",     "Native",     "Native"};
U accent[APP_END] = {0x78efdc, 0xffc674, 0xaab8ff, 0x80dafb, 0xf2a4d5,
               0xbde78b, 0xffad81, 0x83ead4, 0xa9caff, 0xd1afff,
                0x94d8ff, 0x78efdc, 0xffcb98, 0xffadc8, 0xacebff,
                0x0d90ad, 0x8c65c7, 0x2aae88, 0x408ae4,
                0x238bce, 0xb36352, 0xa868ce, 0x309969,
                0x2454cf, 0x726386, 0x266781, 0xcc7731};
#include "window_memory.h"
#include "window_table.h"
int mx = 850, my = 510, held, drag = -1, dx, dy, menu, speed = 1;
int front() {
  for (int i = windowCount - 1; i >= 0; i--)
    if (win[order[i]].shown)
      return order[i];
  return -1;
}
int desktopMode, uptime;
static int desk, autoTheme, manualPalette;
static int recent[2]={-1,-1};
static int promote(int id);
static void releaseCopy(int id);
#include "tabs.h"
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
  uiText(x + 12, y + 8, sel ? ink : white, s);
}
#include "shell_icons.h"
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
int cursor, hist, indexh;
static char draft[LINE];
static int draftPos, scrollRows;
static int termRows(int h) { return min(LOG_ROWS, 10 + (h - 420) / 26); }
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
    int n = 0;
    while (s[n] && n < 60)
      n = step(s, n);
    memcpy(logbuf[LOG_ROWS - 1], s, n);
    logbuf[LOG_ROWS - 1][n] = 0;
    s += n;
  } while (*s);
}
static void logCount(char *label, int count) {
  char line[64];
  copy(line, label);
  copy(line + length(line), num(count));
  logline(line);
}
static void closeApp(int a);
static void browserClose(void);
#include "volume.h"

#define APERTUM_DESKTOP
static int openNoteHere(void);
#include "fs.h"

#include "process.h"
static void usbFiles(char *cmd);

static int showImage(int);
static void notify(char *);
static void audioOpen(int id);
#include "explorer.h"
#include "pictures.h"
#include "utilities.h"

static void resetShortcuts(void);
static void changeDesk(int next) {
  if (next == desk) return;
  resetShortcuts();
  for (int i=0;i<windowCount;i++) {
    if (win[i].owner==desk) win[i].visible=desktopMode ? win[i].saved : win[i].shown;
    win[i].shown=win[i].active && win[i].owner==next && win[i].visible;
  }
  desk=next;
  menu=desktopMode=0;
  drag=sizing=-1;
}
static void svcSessionReset(void);
static void accountLogout(void);
#include "control.h"
void edit(char *, int *, int, int, char, int);
static const int quick[]={FILES,NOTE,SET,CALC,PAINT,VIEW};
#include "native/api.h"
static int nativeLaunch(U,int);
static void accountsOpen(void);
static int serviceCommand(char *inputLine);
#include "launcher.h"
#include "webtext.h"
static void browserStatus(const char *);
static int browserReceive(const B *, U, int);
#include "network.h"
#include "audio.h"
#include "shell.h"
static int svcHttpEnabled(void);
static int svcNetEnabled(void);
static int svcAdmin(void) { return currentUid==0; }
#include "netcmd.h"
#include "browser.h"
#include "native_apps.h"
#include "flow_service.h"
#include "services.h"
#include "session.h"
#include "accounts.h"
#ifdef APERTUM_INSTALLER
#include "ssd_install.h"
#endif
static void apuCommand(char *input);
static void hardwareReport(void);
void command() {
  scrollRows = 0;
  if (!*line)
    return;
  for (int i = 11; i > 0; i--)
    copy(history[i], history[i - 1]);
  copy(history[0], line);
  hist = min(hist + 1, 12);
  indexh = -1;
  logline(line);
  if (flowCommand(line) || nativeCommand(line) || accountCommand(line) || shareCommand(line) ||
      unitCommand(line) || serviceCommand(line) || networkCommand(line)) {
    cursor = line[0] = 0;
    return;
  }
#ifdef APERTUM_INSTALLER
  if (eq(line,"install")) ssdOpen();
  else
#endif
  if (eq(line, "usb") || starts((B *)line,"usb ")) usbFiles(line);
  else if (eq(line,"update") || starts((B *)line,"update ")) apuCommand(line);
  else if (eq(line,"report")) hardwareReport();
  else if (eq(line,"audio")) audioInfo();
  else if (eq(line,"audio stop")) { audioStop();audioInfo(); }
  else if (starts((B *)line,"play ")) audioPlay(line+5);
  else if (eq(line,"io") || eq(line,"io status")) streamInfo();
  else if (eq(line,"io cancel")) streamCancel();
  else if (eq(line, "disks")) {
    if (liveMode) logline("System: Live RAM");
    if (ambiguousVolume) logline("Multiple Apertum disks. Writes blocked.");
    if (driveOverflow) logline("Device limit reached.");
    for (U i = 0; i < DRIVE_LIMIT; i++) {
      Drive *d = drives+i;
      if (!d->request && d != systemDrive) continue;
      logline(d->name);
      if (d->serial[0]) logline(d->serial);
      a4Log("MiB  ",d->sectors/2048);
      logline(d->failed ? "I/O stopped" : d == systemDrive ? (afs4 ? "Active AFS4" : "Active AFS3") : "Detected");
      logCount("Sectors read: ", d->reads);
      logCount("Sectors written: ", d->writes);
      logCount("Flushes: ", d->flushes);
    }
  } else if (eq(line, "calc"))
    openapp(CALC);
  else if (eq(line, "paint"))
    openapp(PAINT);
  else if (eq(line, "gallery"))
    openapp(VIEW);
  else if (eq(line, "games"))
    openapp(GAMES);
  else if (eq(line, "browser"))
    openapp(BROWSER);
  else if (starts((B *)line, "browser ")) {
    if (length(line + 8) >= sizeof browser.url)
      logline("URL too long");
    else {
      copy(browser.url, line + 8);
      browser.cursor = length(browser.url);
      openapp(BROWSER);
      browserGo();
    }
  } else if (eq(line, "trash")) {
    trashView = 1;
    selection = 0;
    form = 0;
    pkgView = -1;
    listDir();
    openapp(FILES);
  } else if (eq(line, "sync"))
    logline(syncVolume() ? (liveMode ? "Saved to RAM" : "Saved to disk") : "Disk error");
  else if (eq(line, "volume")) {
    if (afs4 && mounted && !ioError) a4Space();
    else logline(ioError ? "DISK ERROR" : (liveMode ? "Live / AFS3 / RAM only" : "Apertum Data / AFS3 / 256 MiB"));
    int used = 0, deleted = 0;
    for (int i = 0; i < COUNT; i++) {
      used += !!nodes[i].type || privateSlot(i);
      deleted += !!nodes[i].flags;
    }
    logline("Available entries (768 total):");
    logline(num(COUNT - used));
    logline("Trash items:");
    logline(num(deleted));
    logline("Committed generation:");
    logline(num(generation));
  } else if (eq(line, "help")) {
    logline("users expand | users enable/disable NAME | users quota");
    logline("users init NAME | users add NAME | users | passwd | switch");
    logline("journal | read FILE | find TEXT | plot | monitor | runtime");
    logline("unit list | enable | disable | status | bind | call");
    logline("share list | share send USER FILE | share get FROM FILE");
    logline("svc | svc list | svc status NAME | svc log | isolation");
    logline("net | net test | get URL | pkg online | pkg fetch ID");
    logline("browser [http:// or https:// URL]");
    logline("disks volume sync trash calc paint gallery games Alt+Shift: RU/EN");
    logline("ls  cat  new  files  settings  timer  clear");
    logline("audio | play FILE.wav | audio stop | pci | report | update");
    logline("info cpu input mem video whoami  lock reboot shutdown gui help");
    logline("tasks  exit  logout  wait (Ctrl+C to cancel)");
#ifdef APERTUM_INSTALLER
    logline("install    SATA, NVMe or VirtIO installer");
#endif
    if (afs4) {
      logline("stat NAME | verify NAME | mkfile NAME MiB [byte]");
      logline("io status | io cancel | Ctrl+C on empty prompt");
    }
    logline("mkdir cd pwd touch write append cp mv rm rmdir open");
    logline("pkg search | install | list | info | verify | remove");
    logline("pkg policy | trust FILE PIN | revoke PIN | rollback ID | restore ID");
    logline("pkg policyx | trustx FILE PIN | revokex PIN");
    logline("run ID   ps   kill PID   nice PID 1..4");
    logline("usb ls | usb get NAME.TXT | usb put NAME.TXT");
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
  else if (eq(line, "whoami")) {
    logline(profiled() ? fs.profiles.user[currentUid].name : "local");
    logline(svcAdmin() ? "Administrator" : "Standard user");
  } else if (eq(line,"cpu")) {
    logCount("Enabled in MADT  ",apLayout.available);
    logCount("CPL3 CPUs        ",userReady()?userApCount+1:0);
    logCount("AP A1 quanta     ",userApSlices-nativeApSlices);
    logCount("AP page faults   ",userApFaults);
    logCount("AP timeouts      ",userApTimeouts);
    logCount("BSP sleeps       ",apSleeps);
    logCount("CPUs online      ",smpOnline);
    logCount("Failed starts/IPIs ",smpFailed);
    U jobs=0;
    for (U j=1;j<smpOnline;j++) jobs+=__atomic_load_n(&apThreads[j].runs,__ATOMIC_RELAXED);
    logCount("Completed AP jobs ",jobs);
  } else if (eq(line,"pci")) {
    logline("PCI segment 0");
    logCount("Buses           ",pciBusCount);
    logCount("Functions       ",pciFunctionCount);
    logCount("Ignored bridges ",pciRejected);
    logCount("AHCI ports      ",ahciCount);
    logCount("NVMe controllers ",nvCount);
    logCount("VirtIO disks    ",vbCount);
  } else if (eq(line, "isolation")) {
    logline(userReady() ? "A1 ring 3 / CR3 / NX / guard pages OK" : "A1 disabled");
    logCount("Self-test error  ",userTestError);
    logCount("Exception vector  ",userTestTrap);
    logCount("A1 quanta  ",a1Quanta);
    logCount("A1 faults  ",a1Faults);
  }
  else if (eq(line, "input")) {
    logline(!psMouseReady ? "PS/2 mouse: no ACK" :
            psMouse.id ? "PS/2 mouse: wheel" : "PS/2 mouse: standard");
    logline(vi.common ? "VirtIO tablet: active" : "VirtIO tablet: inactive");
    U hubs=0,hosts=0,keyboards=0,pointers=0,transfers=0,errors=0;
    for (U h=0;h<xCount;h++) {
      XController *c=xHosts+h;
      hosts+=c->running;
      transfers+=c->completions;
      errors+=c->errors;
      for (U i=0;i<X_SLOTS;i++) {
        if (!c->dev[i].slot) continue;
        keyboards+=c->dev[i].kind==X_KEYBOARD;
        pointers+=c->dev[i].kind==X_POINTER;
        hubs+=c->dev[i].kind==X_HUB;
      }
    }
    logCount("USB hubs: ",hubs);
    logCount("USB hosts: ",hosts);
    logline(hosts ? "xHCI: running" : errors ? "xHCI: stopped" : "xHCI: absent");
    logCount("USB keyboards: ", keyboards);
    logCount("USB pointers: ", pointers);
    logCount("Interrupt transfers: ", transfers);
    logCount("Controller / transfer errors: ", errors);
  } else if (eq(line,"heap")) {
    logline("AHM1 / private demand-paged RAM");
    a4Log("Reserved pages     ",vmPages);
    a4Log("Resident pages     ",vmResident);
    a4Log("Promised pages     ",frameHeld);
    a4Log("Page faults        ",vmFaults);
    a4Log("Failed allocations ",vmDenials);
    a4Log("Per app MiB        ",AHM_MAX_PAGES/256);
    a4Log("Per user MiB       ",VM_PER_UID/256);
    a4Log("User pages         ",vmByUid[currentUid]);
  } else if (eq(line, "mem")) {
    logline("Native " NATIVE_VERSION " / 4 KiB pages / identity map");
    logCount("Managed pages: ", frameTotal);
    logCount("Demand faults  ",demandFaults);
    logCount("Lazy pages     ",demandLive);
    logCount("Free pages: ", frameFree);
    logCount("Page table pages: ", tablePages);
    logCount("Stack KiB: ", STACK_PAGES * 4);
    logline(nxBit ? "NX on managed RAM: yes" : "NX on managed RAM: no");
    logline(memoryCheck() ? "Memory check passed" : "Memory check failed");
  } else if (eq(line, "video")) {
    logline(vg.active?"VirtIO GPU / 32 bpp":"UEFI GOP / 32 bpp");
    logline(vg.active?"Present: VirtIO 2D":vg.failed?"VirtIO 2D unavailable":
            svgaDamage ? "Present: VMSVGA damage FIFO" : "Present: framebuffer");
    logline(svgaFifo && !svgaCursorFailed ? "Cursor: VMSVGA overlay" : "Cursor: software");
    logline(vgStaged?"Preferred mode: native":edidFound ? "Preferred mode: EDID" : "Preferred mode: EFI");
    char mode[60];
    copy(mode, num(preferredW));
    copy(mode + length(mode), " x ");
    copy(mode + length(mode), num(preferredH));
    logline(mode);
    copy(mode, num(W));
    copy(mode + length(mode), " x ");
    copy(mode + length(mode), num(H));
    copy(mode + length(mode), swapRGB ? " RGB" : " BGR");
    logline(mode);
    logline("Scanline (pixels)");
    logline(num(pitch));
    logline("Compatible modes");
    logline(num(modeCount));
  } else if (eq(line, "info")) {
    logline(vg.active?"Apertum Native " NATIVE_VERSION " / x86_64 / VirtIO":
                      "Apertum Native " NATIVE_VERSION " / x86_64 / GOP");
    logline("Managed MiB at boot:");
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
  else if (eq(line, "exit")) {
    closeApp(TERM);
    return; // Closing may have promoted a terminal with its own draft.
  }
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
  browserClose();
  audioInit();
  mx = W * 5 / 6;
  my = H * 2 / 3;
  for (int i = 0; i < windowCount; i++) {
    order[i] = i;
    win[i] = initialWindow(i);
  }
  copy(names[0], "welcome.txt");
  copy(files[0], "Apertum OS / Horizon\n\nF2  Files     F3  Editor     F4  "
                 "Terminal\nF5  Settings  F6  Stopwatch  F10 Lock\n\nAlt+Shift  RU / "
                 "EN\nF11 Maximize  Esc Minimize   Tab "
                 "Switch\n\nFiles and settings are saved to disk.");
  calcInput('c');
  newGame(0);
#ifdef APERTUM_LIVE
  copy(files[0], "Live session. Files are in RAM only. Reboot clears all changes.");
#endif
  loadVolume();
  apsMount();
  svcMountPolicy();
  if(safeBoot){solid=1;still=1;autoTheme=0;}
  if(liveMode && mounted){create(ROOT,"Документы",DIR);create(ROOT,"Изображения",DIR);create(ROOT,"Проекты",DIR);}
  if (!mounted) {
    file = 0;
    files[0][0] = 0;
    copy(nodes[0].name, "recovery.txt");
    nodes[0].type = TXT;
    nodes[0].parent = ROOT;
  }
  colors();
  accent[0] = mint;
  if (profiled()) accountLogout();
  else imports();
  listDir();
  landscape();
  syncVolume();
  logline("Apertum shell Native " NATIVE_VERSION "   |   help");
  indexh = -1;
  notify(ioError     ? "Ошибка диска"
         : recovered ? "Восстановлен индекс AFS"
                     : liveMode ? "Live   Файлы временные" : "Native " NATIVE_VERSION " готова к работе");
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
void password(int k, char c) {
  if (accountKey(k,c)) return;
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
// Cursor offsets count bytes. Move only along the editor's glyph boundaries.
static int wordEdge(int p, int right) {
  if (right) {
    while (line[p] && line[p] != ' ') p = step(line,p);
    while (line[p] == ' ') p = step(line,p);
  } else {
    while (p && line[back(line,p)] == ' ') p = back(line,p);
    while (p && line[back(line,p)] != ' ') p = back(line,p);
  }
  return p;
}
static void terminalKey(int k, char c, int ctrl) {
  if (k == 73 || k == 81) {
    int rows = termRows(win[TERM].full ? workHeight : win[TERM].h);
    scrollRows = clamp(scrollRows + (k == 73 ? rows-1 : 1-rows),0,LOG_ROWS-rows);
    return;
  }
  scrollRows = 0;
  if (k == 28) { command(); return; }
  if (k == 72 || k == 80) {
    int next = clamp(indexh + (k == 72 ? 1 : -1), -1, hist-1);
    if (next == indexh) return;
    if (indexh < 0) { copy(draft,line); draftPos = cursor; }
    indexh = next;
    copy(line,indexh < 0 ? draft : history[indexh]);
    cursor = indexh < 0 ? draftPos : length(line);
    return;
  }
  if (!ctrl) { edit(line,&cursor,LINE,k,c,ru); return; }
  switch (k) {
    case 75: case 77: cursor = wordEdge(cursor,k==77); break;
    case 30: cursor = 0; break; // Ctrl+A
    case 18: cursor = length(line); break;
    case 37: line[cursor] = 0; break;
    case 22: case 14: case 17: {
      int first = k == 22 ? 0 : wordEdge(cursor,0);
      if (first < cursor) {
        for (int i=0;;i++) if (!(line[first+i]=line[cursor+i])) break;
        cursor = first;
      }
      break;
    }
  }
}
#include "instances.h"
#include "notepad.h"
#include "navigation.h"
#include "word_delete.h"
#include "keyboard.h"
#include "workspace.h"
#include "scrollbars.h"
#include "suspended.h"
void key(int k) {
  if (!(k&128)) scrollCapture.kind=0;
  if (!keyPress(k)) {
    if (popup==ALT_PANEL && !keyboard.alt && (k==184 || k==228)) chooseFrame();
    return;
  }
  int shift=keyboard.shift, ctrl=keyboard.ctrl, alt=keyboard.alt, super=keyboard.super;
#ifdef APERTUM_INSTALLER
  if (ssdStage) { ssdKey(k,keyCharacter(k,0)); return; }
#endif
  if (lock && (ctrl || alt || super)) return;
  char c=keyCharacter(k,ru && !lock);
  if (!lock && !dialog) {
    if (front()>=APP_END) promote(front());
    if (workspaceKey(k,c)) return;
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
  if (!lock && !alt && !super && k==83 && !dialog && !menu &&
      front()>=A1_END && front()<APP_END && (nativePorts[front()-A1_END].caps&AP_RIGHT_DOCUMENT)) {
    nativeKey(front(),k,c,ctrl,shift);
    return;
  }
  if (!lock && !alt && !super && k==83 && startDeleting(ctrl)) return;
  if (!lock && dialog) {
    handleDialog(k);
    return;
  }
  if (!lock && !dialog && !menu && !alt && !super && k==71) {
    if (front()>=A1_END && front()<APP_END) { nativeKey(front(),k,c,ctrl,shift); return; }
    if (front()==FILES && !form && pkgView<0 && ctrl) { fileNavigate(0,shift); return; }
#ifdef APERTUM_VM
    if (front()==BROWSER) {
      Window t=win[BROWSER];
      browserKey(k,c,ctrl,t.full ? W : t.w,t.full ? workHeight : t.h);
      return;
    }
#endif
  }
  if (!lock && !ctrl && !alt && !super && k==71) {
    toggleMenu();
    return;
  }
  if (!lock && ctrl && !alt && k==71) {
    if (menu) queryPos=0;
    else if (front()==TERM) cursor=0;
    else if (front()==NOTE) { if (note.picking) note.row=note.first=0; else pos=note.manual=0; }
    else if (front()==FILES && (form==1 || form==2)) namePos=0;
#ifdef APERTUM_VM
    else if (front()==BROWSER) browser.cursor=0;
#endif
    return;
  }
  if (!lock && menu && !alt && !ctrl && !super && (k<59 || k>=69)) {
    launcherKey(k,c);
    return;
  }
  if (lock) {
    password(k, c);
    return;
  }
  int a = front();

  if (ctrl && !alt && !super && a>=0 && a<APP_END) {
    if (a<BUILTIN && k==15) { cycleTab(a,shift); return; }
    if (k==17) { requestClose(a); return; }
  }
  if(ctrl && (alt || super) && (k==75 || k==77)){
    changeDesk((desk+(k==75?2:1))%3);
    notify(desk==0?"Рабочий стол 1":desk==1?"Рабочий стол 2":"Рабочий стол 3");return;
  }
  if(super && a>=0 && (k==75||k==77||k==72||k==80)){
    placeWindow(win+a,k);
    return;
  }
  if ((ctrl && alt && k == 83) || k == 67) {
    modal(POWER);
    return;
  }
  if (alt && k == 62) {
    requestClose(a);
    return;
  }
  if (super && k == 38)
    k = 68;
  if (ctrl && k == 46 && a == TERM) {
    if (!*line && streamActive()) { streamCancel(); return; }
    scrollRows = waiting = cursor = line[0] = 0;
    indexh = -1;
    logline("^C");
    return;
  }

  if (a==FILES && ctrl && !alt && !super && k==18 && !form && pkgView<0 && !menu) {
    if (trashView || selection<0 || selection>=items ||
        !nativeLaunch(NATIVE_EDITOR,focusList[selection])) notify("Выберите доступный текстовый файл");
    return;
  }
  if (a==FILES && fileShortcut(k,ctrl,shift,alt,super)) return;
  if (k >= 59 && k <= 64) {
    openLocal(k - 59);
    return;
  }

  if (k == 68) {
    lock = passlen ? 3 : 1;
    menu = 0;
    return;
  }
  if (k==15 && !ctrl && a>=A1_END && a<APP_END && (nativePorts[a-A1_END].caps&AP_RIGHT_DOCUMENT)) {
    nativeKey(a,k,c,ctrl,shift);
    return;
  }
  if (k == 15) {
    /* clean desktop */
    for (int i = 0; i < windowCount; i++)
      if (win[order[i]].shown) {
        openapp(order[i]);
        break;
      }
    return;
  }
  if (k == 1 && a == NOTE && note.picking) {
    note.picking = 0;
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
    requestClose(a);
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
    if (waiting)
      return;
    terminalKey(k,c,ctrl);
  }
  if (a == NOTE && !menu && !alt && !super)
    noteKey(k, c, ctrl, shift);
  if (a == BROWSER)
    browserKey(k,c,ctrl,win[a].full ? W : win[a].w,win[a].full ? workHeight : win[a].h);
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
  if (a>=A1_END && a<APP_END) nativeKey(a,k,c,ctrl,shift);
  else if (a >= BUILTIN && a < A1_END)
    processKey(&proc[a], c ? (B)c : 256 + k);
  if (a == SET && c >= '1' && c <= '5') settingsSelect(c-'1');
}
#include "pointer.h"
#include "windows.h"
void draw(int h, int m, int s, int moving) {
  if(autoTheme && palette!=(h<7||h>=19)){setPalette(h<7||h>=19);moving=0;}
  static int cached = -1, lowerCount;
#ifdef APERTUM_INSTALLER
  if (ssdStage) {
    cached=-1;
    recording=regionCount=0;
    ssdDraw();
    presentDisplay(0,0,W,H);
    pointerFrame();
    return;
  }
#endif
  static Window old;
  int topWindow = drag >= 0 ? drag : sizing;
  if (lock || menu || dialog || popup || edgePreview || topWindow != front() ||
      (topWindow>=0 && win[topWindow].full))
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
  for (int id=APP_END;id<windowCount;id++) {
    if (!win[id].active || win[id].app!=TIMER) continue;
    UtilityView *v=win[id].view;
    if (v->running && previous>=0) v->elapsed+=(s+60-previous)%60;
  }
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
  xCollect();
  copyPixels(buf[0], wall, surfaceBytes / 4);
  xCollect();
  if (accountPrompt) drawAccount();
  else if (lock) {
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
    txt(midX + 232, midY + 412, 0xffac99, error);
    if (profiled() && lock==3) {
      button(midX+232,midY+466,268,"F2   Сменить пользователя",0);
      button(midX+612,midY+466,176,"Войти",1);
    } else txt(midX+232,midY+460,muted,"Пароль действует до завершения сеанса.");
    if (lock != 3)
      txt(midX + 232, midY + 492, mint, "Esc   Отмена");
  } else {
    desktopShortcuts(0);
    for (int i = 0; i < windowCount; i++)
      if (win[order[i]].shown) {
        if (order[i] == topWindow) {
          cached = topWindow;
          lowerCount = regionCount;
          copyPixels(underWindow, buf[0], surfaceBytes / 4);
        }
        window(order[i]);
        xCollect();
      }
  panels:
    if (topWindow >= 0)
      old = win[topWindow];
    drawSnap();
    drawTaskbar(time);
    if(menu) drawLauncher();
    drawShell();
    if (popup == 3)
      networkPanel(0);
    if (popup == DOCK_ACTIONS) dockMenu(0);
    if (popup == FILE_ACTIONS) fileMenu(0);
    if (popup == ACCOUNT_PANEL) accountsPanel(0);
    if (popup == SERVICE_PANEL) servicePanel(0);
    if (popup == RUN_PANEL) runPanel(0);
    if (popup == QUICK_PANEL) quickPanel(0);
    if (popup == VIEW_PANEL || popup == ALT_PANEL) workspaceView(0);
    if (dialog)
      drawDialog();
    drawPanelScroll();
  }
  recording = 0;
  xCollect();
  presentDisplay(l, t, r, b);
  if (reuse) {
    presentDisplay(0, 0, W, 40);
    presentDisplay(0, dockY - 64, W, H);
  }
  pointerFrame();
}
