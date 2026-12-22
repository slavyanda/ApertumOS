// A1 virtual instruction set. One instruction cannot loop or perform host I/O.
typedef struct {
  U magic, size, crc, arch, minOS, rights, deps, count;
  char id[24], name[24], author[24], version[16], description[72];
  B reserved[64];
} Package;
typedef struct {
  B op, d, r, x;
  U k;
} Ins;
_Static_assert(sizeof(Package) == 256 && sizeof(Ins) == 8, "ABI");
typedef struct {
  U pid, pc, reg[16], ram[16384], key, priority, seed, steps;
  L wake;
  int halted, stopped;
  B code[32768];
  char output[6][55];
  U bar[6];
} Process;
static Process proc[N];
static U nextPid = 100;
static int pkgView = -1, pkgPage;
static char *notice = "";
static int printable(char *s, int cap) {
  for (int i = 0; i < cap; i++) {
    if (!s[i])
      return i > 0;
    if (s[i] < 32 || s[i] > 126)
      return 0;
  }
  return 0;
}
static int verified(Package *p, U size) {
  if (size < 264 || size > 32768 || p->magic != 0x314b5041 || p->size != size ||
      p->arch != 1 || p->minOS > 50 || p->rights != 1 || p->deps || !p->count ||
      p->count > 2048 || 256 + p->count * 8 > size)
    return 0;
  U crc = p->crc;
  p->crc = 0;
  U expected = checksum(p, size);
  p->crc = crc;
  if (crc != expected || !printable(p->id, 24) || !printable(p->name, 24) ||
      !printable(p->author, 24) || !printable(p->version, 16) ||
      !printable(p->description, 72))
    return 0;
  for (char *s = p->id; *s; s++)
    if (!((*s >= 'a' && *s <= 'z') ||
          (s > p->id && ((*s >= '0' && *s <= '9') || *s == '_' || *s == '-'))))
      return 0;
  Ins *code = (Ins *)(p + 1);
  for (U j = 0; j < p->count; j++) {
    Ins i = code[j];
    if (i.op > 23 || i.r >= 16 || i.d >= 16)
      return 0;
    if ((i.op >= 2 && i.op <= 6) && i.x >= 16)
      return 0;
    if (i.op >= 9 && i.op <= 12 && i.k >= p->count)
      return 0;
    if (i.op >= 15 && i.op <= 17 && i.d >= 6)
      return 0;
    if (i.op == 15 && (i.k < 256 + p->count * 8 || i.k >= size ||
                       !printable((char *)p + i.k, min(size - i.k, 55))))
      return 0;
    if ((i.op == 17 || i.op == 18) && !i.k)
      return 0;
    if (i.op == 14 && i.k > 8640000)
      return 0;
  }
  return 1;
}
static int okPkg(int j) {
  return j >= 0 && j < COUNT &&
         (nodes[j].type == PKG || nodes[j].type == APP) &&
         verified((Package *)files[j], nodes[j].size);
}
static void imports() {
  U table[128];
  enum { WIDE_DROP = STORE + COUNT * 512 };
  _Static_assert(WIDE_DROP + 16 * 257 < SECTORS - 34, "import bounds");
  static B data[257 * 512];
  if (!mounted || !transfer(DROP, table, 1, 0) ||
      (table[0] != 0x31504f44 && table[0] != 0x32504f44) ||
      table[1] == fs.batch || table[2] > 16 ||
      checksum(table, 508) != table[127])
    return;
  for (U i = 0; i < table[2]; i++) {
    U size = table[3 + i];
    U lba = size > 32768 ? WIDE_DROP + i * 257 : DROP + 1 + i * 64;
    if (size < 64 || size > sizeof data ||
        (size > 32768 && table[0] != 0x32504f44) ||
        !transfer(lba, data, (size + 511) / 512, 0))
      continue;
    if (dword(data) == 0x314c4946 || dword(data) == 0x324c4946) {
      U header = dword(data) == 0x314c4946 ? 64 : 272;
      if (size < header)
        continue;
      U n = dword(data + 4), kind = dword(data + 12);
      char *name = (char *)data + 16;
      if (name[header == 64 ? 39 : 255] || !legal(name) || n >= CAP ||
          n != size - header || checksum(data + header, n) != dword(data + 8) ||
          (kind != TXT && kind != BIN))
        continue;
      if (kind == TXT) {
        int good = 1;
        for (U k = 0; k < n; k++) {
          B ch = data[header + k];
          if (!ch) {
            good = 0;
            break;
          }
          if (ch >= 128 && ((ch != 208 && ch != 209) || ++k >= n ||
                            (data[header + k] & 192) != 128)) {
            good = 0;
            break;
          }
        }
        if (!good)
          continue;
      }
      char dest[256];
      copy(dest, name);
      for (int q = 1; idByName(INBOX, dest) >= 0 && q < COUNT; q++) {
        dest[0] = 0;
        copy(dest, num(q));
        copy(dest + length(dest), "-");
        int j = length(dest);
        for (int k = 0; name[k] && j < 255; k++)
          dest[j++] = name[k];
        if (j && ((B)dest[j - 1] >= 192))
          j--;
        dest[j] = 0;
      }
      int j = create(INBOX, dest, kind);
      if (j < 0) {
        logline("Inbox full");
        return;
      }
      memcpy(files[j], data + header, n);
      nodes[j].size = n;
      continue;
    }
    Package *p = (Package *)data;
    if (size > 32768 || !verified(p, size)) {
      logline("Package rejected");
      continue;
    }
    char name[40];
    copy(name, p->id);
    copy(name + length(name), ".ospkg");
    int j = idByName(INBOX, name);
    if (j < 0)
      j = create(INBOX, name, PKG);
    if (j < 0 || nodes[j].type != PKG) {
      logline("Inbox full");
      return;
    }
    memcpy(files[j], data, size);
    nodes[j].size = size;
    changed[j] = 1;
  }
  fs.batch = table[1];
  syncVolume();
  listDir();
}
#include "bundled.h"
static void seedPackage(char *name,B *data,U size) {
  if(!verified((Package *)data,size) || idByName(INBOX,name)>=0)return;
  int i=create(INBOX,name,PKG);
  if(i>=0){memcpy(files[i],data,size);nodes[i].size=size;}
}
static void seedPackages(void) {
  if(!mounted || fs.pad[2] || nodes[INBOX].type!=DIR)return;
  seedPackage("counter.ospkg",example_counter,sizeof example_counter);
  seedPackage("dice.ospkg",example_dice,sizeof example_dice);
  fs.pad[2]=1;
}
static int installed(char *id) { return idByName(APPS, id); }
static int installPkg(int j) {
  if (!okPkg(j) || nodes[j].type != PKG || !syncVolume())
    return 0;
  Package *p = (Package *)files[j];
  int dest = installed(p->id);
  int fresh = dest < 0;
  if (fresh)
    dest = create(APPS, p->id, APP);
  if (dest < 0 || nodes[dest].type != APP)
    return 0;
  static B backup[CAP];
  Node old = nodes[dest];
  memcpy(backup, files[dest], CAP);
  memcpy(files[dest], files[j], p->size);
  nodes[dest].size = p->size;
  changed[dest] = 1;
  if (!syncVolume()) {
    if (fresh)
      erase(dest);
    else {
      memcpy(files[dest], backup, CAP);
      nodes[dest] = old;
      changed[dest] = 0;
    }
    return 0;
  }
  listDir();
  return 1;
}
static int removePkg(int j) {
  if (j < 0 || j >= COUNT || nodes[j].type != APP || !syncVolume())
    return 0;
  Node old = nodes[j];
  nodes[j] = (Node){0};
  if (!syncVolume()) {
    nodes[j] = old;
    return 0;
  }
  for (int a = BUILTIN; a < N; a++)
    if (win[a].active && eq(((Package *)proc[a].code)->id, old.name))
      closeApp(a);
  erase(j);
  listDir();
  return 1;
}
static int spawn(int j) {
  if (!okPkg(j) || nodes[j].type != APP)
    return 0;
  for (int a = BUILTIN; a < N; a++)
    if (!win[a].active) {
      Process *p = proc + a;
      memset(p, 0, sizeof *p);
      p->pid = nextPid++;
      p->priority = 2;
      p->seed = rnd() + p->pid;
      memcpy(p->code, files[j], nodes[j].size);
      title[a] = ((Package *)p->code)->name;
      win[a].x = midX + 110 + 58 * (a - BUILTIN);
      win[a].y = midY + 84 + 52 * (a - BUILTIN);
      openapp(a);
      return 1;
    }
  return 0;
}
static void unsignedStr(char *s, U n) {
  int j = 0;
  do {
    s[j++] = '0' + n % 10;
    n /= 10;
  } while (n);
  s[j] = 0;
  for (int i = 0; i < j / 2; i++) {
    char c = s[i];
    s[i] = s[j - i - 1];
    s[j - i - 1] = c;
  }
}
static L runtimeClock;
static int schedule() {
  int dirty = 0;
  for (int a = BUILTIN; a < N; a++) {
    Process *p = proc + a;
    if (!win[a].active || p->halted || p->stopped || p->wake > runtimeClock)
      continue;
    Package *pkg = (Package *)p->code;
    for (U budget = p->priority * 256; budget; budget--) {
      if (p->pc >= pkg->count)
        goto faulted;
      Ins i = ((Ins *)(pkg + 1))[p->pc++];
      p->steps++;
      U d = i.d, r = p->reg[i.r], x = i.x, k = i.k, *v = p->reg;
      switch (i.op) {
      case 0:
        closeApp(a);
        dirty = 1;
        goto done;
      case 1:
        v[d] = k;
        break;
      case 2:
        v[d] = r + v[x];
        break;
      case 3:
        v[d] = r - v[x];
        break;
      case 4:
        v[d] = r * v[x];
        break;
      case 5:
        if (!v[x])
          goto faulted;
        v[d] = r / v[x];
        break;
      case 6:
        if (!v[x])
          goto faulted;
        v[d] = r % v[x];
        break;
      case 7:
        v[d] = r;
        break;
      case 8:
        v[d] += k;
        break;
      case 9:
        p->pc = k;
        break;
      case 10:
        if (!v[d])
          p->pc = k;
        break;
      case 11:
        if (v[d])
          p->pc = k;
        break;
      case 12:
        if (v[d] == x)
          p->pc = k;
        break;
      case 13:
        v[d] = p->key;
        p->key = 0;
        break;
      case 14:
        p->wake = runtimeClock + k;
        goto done;
      case 15:
        copy(p->output[d], (char *)pkg + k);
        p->bar[d] = 0;
        dirty = 1;
        break;
      case 16:
        unsignedStr(p->output[d], r);
        p->bar[d] = 0;
        dirty = 1;
        break;
      case 17:
        p->bar[d] = 1 + (r >= k ? 480 : (L)480 * r / k);
        dirty = 1;
        break;
      case 18:
        p->seed = p->seed * 1664525 + 1013904223;
        v[d] = (p->seed >> 8) % k;
        break;
      case 19:
        if (r >= 16384)
          goto faulted;
        p->ram[r] = v[d];
        break;
      case 20:
        if (r >= 16384)
          goto faulted;
        v[d] = p->ram[r];
        break;
      case 21:
        memset(p->output, 0, sizeof p->output);
        memset(p->bar, 0, sizeof p->bar);
        dirty = 1;
        break;
      case 22:
        v[d] = runtimeClock;
        break;
      case 23:
        goto done;
      default:
        goto faulted;
      }
    }
    continue;
  faulted:
    p->halted = 1;
    dirty = 1;
  done:;
  }
  return dirty;
}
static void processWindow(int a, int x, int y) {
  Process *p = proc + a;
  int u = txt(x, y, mint, "PID ");
  u = txt(u, y, mint, num(p->pid));
  txt(u, y, muted, "    A1    /    64 KiB    /    isolated");
  for (int j = 0; j < 6; j++) {
    int v = y + 48 + j * 43;
    if (p->bar[j]) {
      card(x, v, 480, 14, ink);
      box(x, v, p->bar[j] - 1, 14, mint);
    } else
      txt(x, v, white, p->output[j]);
  }
  if(p->stopped) txt(x,y+311,mint,"Пауза   kill -CONT PID");
  else if (p->halted)
    txt(x, y + 311, 0xff9980, "Ошибка программы. Процесс остановлен.");
  else {
    char buf[16];
    unsignedStr(buf, p->steps);
    txt(txt(x, y + 311, muted, "Инструкций   "), y + 311, mint, buf);
  }
}
static int pkgAt(int p, int n) {
  for (int i = 0; i < COUNT; i++)
    if (nodes[i].parent == p && nodes[i].type && n-- == 0)
      return i;
  return -1;
}
static int inboxItem(char *name) {
  int j = resolve(name);
  if (j >= 0 && j < COUNT && nodes[j].type == PKG)
    return j;
  j = idByName(INBOX, name);
  if (j >= 0)
    return j;
  if (length(name) > 23)
    return -1;
  char fn[40];
  copy(fn, name);
  copy(fn + length(fn), ".ospkg");
  return idByName(INBOX, fn);
}
static void ps() {
  for (int a = BUILTIN; a < N; a++)
    if (win[a].active) {
      Process *p = proc + a;
      char row[61];
      copy(row, num(p->pid));
      copy(row + length(row), p->halted ? " FAULT " : p->stopped ? " STOP "
                              : p->wake > runtimeClock ? " SLEEP "
                                                       : " READY ");
      copy(row + length(row), title[a]);
      logline(row);
    }
}
static int decimal(char *s) {
  int v = 0;
  if (!*s)
    return -1;
  while (*s) {
    if (*s < '0' || *s > '9' || v > 10000000)
      return -1;
    v = v * 10 + *s++ - '0';
  }
  return v;
}
static void shell(char *line) {
  char input[LINE];
  copy(input, line);
  char *t = input, *cmd = word(&t), *a = word(&t), *b = word(&t);
  if (eq(cmd, "pkg")) {
    int i = installed(b);
    if (eq(a, "list") || eq(a, "search")) {
      for (int j = 0; j < COUNT; j++)
        if (!hidden(j) && nodes[j].type == (eq(a, "list") ? APP : PKG)) {
          int k = 0;
          while (b[k] && nodes[j].name[k] == b[k])
            k++;
          if (!b[k])
            logline(nodes[j].name);
        }
      return;
    }
    if (eq(a, "install") || eq(a, "reinstall") || eq(a, "upgrade")) {
      logline(installPkg(inboxItem(b))
                  ? "Installed"
                  : "Invalid or missing package / disk error");
      return;
    }
    if (eq(a, "remove")) {
      logline(removePkg(i) ? "Removed" : "Remove failed");
      return;
    }
    if (i < 0)
      i = inboxItem(b);
    if (eq(a, "verify")) {
      logline(okPkg(i) ? "CRC and ABI OK / unsigned" : "Invalid package");
      return;
    }
    if (eq(a, "info") && okPkg(i)) {
      Package *p = (Package *)files[i];
      logline(p->name);
      logline(p->author);
      logline(p->version);
      logline("A1 / display and keyboard / unsigned");
      return;
    }
    logline("pkg search | list | install | remove | info | verify");
    return;
  }
  if (eq(cmd, "run")) {
    if (!spawn(installed(a)))
      logline("Not installed or no process slot");
    return;
  }
  if (eq(cmd, "ps")) {
    logline("PID STATE NAME");
    ps();
    return;
  }
  if (eq(cmd, "kill") || eq(cmd, "nice")) {
    int signal=eq(cmd,"kill"), stop=eq(a,"-STOP"), resume=eq(a,"-CONT");
    if (signal && (stop || resume || eq(a,"-TERM") || eq(a,"-KILL"))) {
      a=b;
    } else if(signal && *b) {
      logline("usage: kill [-STOP|-CONT|-TERM|-KILL] PID");return;
    }
    if(!signal && (decimal(b)<1 || decimal(b)>4)){
      logline("usage: nice PID 1..4");return;
    }
    if(*t){logline("Unexpected argument");return;}
    for (int j = BUILTIN; j < N; j++)
      if (win[j].active && proc[j].pid == decimal(a)) {
        if(signal && (stop || resume)){
          if(proc[j].halted){logline("Faulted process");return;}
          proc[j].stopped=stop;
        }else if (signal) closeApp(j);
        else
          proc[j].priority = clamp(decimal(b), 1, 4);
        logline("OK");
        return;
      }
    logline("No such PID");
    return;
  }
  if (eq(cmd, "cat")) {
    int j = *a ? resolve(a) : file;
    if (j < 0 || j == ROOT || nodes[j].type != TXT) {
      logline("Not text");
      return;
    }
    for (int p = 0; files[j][p];) {
      char tmp[61] = {0};
      int k = 0;
      while (k < 59 && files[j][p] && files[j][p] != '\n') {
        if ((B)files[j][p] >= 128)
          tmp[k++] = files[j][p++];
        tmp[k++] = files[j][p++];
      }
      if (files[j][p] == '\n')
        p++;
      logline(tmp);
    }
    return;
  }
  fsCmd(cmd, a, b, t);
}
