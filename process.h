#include "a1_schedule.h"
static U nextPid = 100;
static int pkgView = -1, pkgPage;
static char *notice = "";
#include "a1_verify.h"
#ifdef APERTUM_NATIVE
#include "aps_policy.h"
static int nativeLaunchPackage(int id);
static int reservedPid(U pid);
static L publisherChanges[2];
static void unitChanged(char *id);
static void stopPackages(char *id,int native) {
  if (native) unitChanged(id);
  for (int a=BUILTIN;a<APP_END;a++) {
    Package *p=(Package *)proc[a].code;
    if (win[a].active && (a<A1_END || p->magic==APX_MAGIC) &&
        (a>=A1_END)==native && (!id || eq(p->id,id))) closeApp(a);
  }
}
#endif
static int okPkg(int j) {
#ifdef APERTUM_NATIVE
  ApsRecord r,other;
  return apsFile(j,&r,&other);
#else
  return j >= 0 && j < COUNT &&
         (nodes[j].type == PKG || nodes[j].type == APP) &&
         verified((Package *)files[j], nodes[j].size);
#endif
}
static void imports() {
  U table[128];
  enum { WIDE_DROP = STORE + COUNT * 512 };
  _Static_assert(WIDE_DROP + 16 * 257 < SECTORS - 34, "import bounds");
  U wide = WIDE_DROP;
#ifdef APERTUM_AFS4
  if (afs4) wide = BASE+A4_INBOX;
#endif
  static B data[257 * 512];
  if (!mounted || !transfer(DROP, table, 1, 0) ||
      (table[0] != 0x31504f44 && table[0] != 0x32504f44) ||
      table[1] == fs.batch || table[2] > 16 ||
      checksum(table, 508) != table[127])
    return;
  for (U i = 0; i < table[2]; i++) {
    U size = table[3 + i];
    U lba = size > 32768 ? wide + i * 257 : DROP + 1 + i * 64;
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
#ifdef APERTUM_NATIVE
      int suffix=length(name)-4;
      if (kind==BIN && suffix>0 && (eq(name+suffix,".aps") || eq(name+suffix,".apx"))) {
        if (apsImport(data+header,n,eq(name+suffix,".apx"))) kind=PKG;
        else logline("Malformed package / imported as data only");
      }
#endif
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
static int installed(char *id) { return idByName(APPS, id); }
static int installPkg(int j) {
#ifdef APERTUM_NATIVE
  if (!apsInstall(j)) return 0;
  stopPackages(((Package *)files[j])->id,apxRecord((B *)files[j]));
  return 1;
#else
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
#ifdef APERTUM_AFS4
      if (afs4) a4Now[dest]=a4Last[dest];
#endif
      changed[dest] = 0;
    }
    return 0;
  }
  listDir();
  return 1;
#endif
}
static int removePkg(int j) {
#ifdef APERTUM_NATIVE
  if (j>=0 && j<COUNT && nodes[j].name[0]=='@') return 0;
#endif
  if (j < 0 || j >= COUNT || nodes[j].type != APP || !syncVolume())
    return 0;
  Node old = nodes[j];
  nodes[j] = (Node){0};
#ifdef APERTUM_AFS4
  if (afs4) a4Now[j]=(A4Range){0};
#endif
  if (!syncVolume()) {
    nodes[j] = old;
#ifdef APERTUM_AFS4
    if (afs4) a4Now[j]=a4Last[j];
#endif
    return 0;
  }
#ifdef APERTUM_NATIVE
  unitChanged(old.name);
#endif
  for (int a = BUILTIN; a < APP_END; a++)
    if (win[a].active && eq(((Package *)proc[a].code)->id, old.name))
      closeApp(a);
  erase(j);
  listDir();
  return 1;
}
// PID zero denotes an empty receive. Preserve uniqueness across wraparound.
static U allocatePid(void) {
  for (;;) {
    // Reserve the high PID range for supervised services.
    if (nextPid>=0x10000000u) nextPid=100;
    U pid = nextPid++;
    if (!pid) continue;
#ifdef APERTUM_NATIVE
    if (reservedPid(pid)) continue;
#endif
    int a = BUILTIN;
    while (a < APP_END && proc[a].pid != pid) a++;
    if (a == APP_END) return pid;
  }
}
static int spawn(int j) {
#ifdef APERTUM_NATIVE
  if (!apsLaunch(j)) return 0;
  if (apxRecord((B *)files[j])) return nativeLaunchPackage(j);
#else
  if (!okPkg(j) || nodes[j].type != APP) return 0;
#endif
  U payloadSize=((Package *)files[j])->size;
  for (int a = BUILTIN; a < APP_END; a++)
    if (!win[a].active) {
#ifdef APERTUM_NATIVE
      if (a>=A1_END) return 0;
#endif
      Process *p = proc + a;
      releaseProcess(a);
#ifdef APERTUM_USER_MODE
      if (!userLoad(a - BUILTIN, files[j], payloadSize)) {
        a1Faults++;
        return 0;
      }
#endif
      p->pid = allocatePid();
      p->priority = 2;
      p->seed = rnd() + p->pid;
      memcpy(p->code, files[j], payloadSize);
      title[a] = ((Package *)p->code)->name;
      win[a].x = midX + 110 + 58 * (a - BUILTIN);
      win[a].y = midY + 84 + 52 * (a - BUILTIN);
      openapp(a);
      return 1;
    }
  return 0;
}
static void processWindow(int a, int x, int y) {
  Process *p = proc + a;
  int u = txt(x, y, mint, "PID ");
  u = txt(u, y, mint, num(p->pid));
#ifdef APERTUM_USER_MODE
  u=txt(u,y,muted,"    A1    /    CPL3    /    ");
  u=txt(u,y,muted,num(userResident(userSlots[a-BUILTIN])*4));
  txt(u,y,muted," КиБ");
#else
  txt(u,y,muted,"    A1    /    64 KiB");
#endif
  for (int j = 0; j < 6; j++) {
    int v = y + 48 + j * 43;
    if (p->bar[j]) {
      card(x, v, 480, 14, ink);
      box(x, v, p->bar[j] - 1, 14, mint);
    } else
      txt(x, v, white, p->output[j]);
  }
  if (p->halted)
    txt(x, y + 311, 0xff9980, "Ошибка программы. Процесс остановлен.");
  else {
    if (p->paused) txt(x + 252, y + 311, mint, "Пауза    F8 для продолжения");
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
  for (int a = BUILTIN; a < APP_END; a++)
    if (win[a].active) {
      Process *p = proc + a;
      char row[61];
      copy(row, num(p->pid));
      copy(row + length(row), p->halted                ? " FAULT "
                              : p->paused              ? " PAUSED "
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
#ifdef APERTUM_NATIVE
    if (eq(a,"policy")) { apsStatus();return; }
    if (eq(a,"policyx")) { apxStatus();return; }
    int native=eq(a,"trustx") || eq(a,"revokex");
    if (native || eq(a,"trust") || eq(a,"revoke")) {
      int revoke=eq(a,"revoke") || eq(a,"revokex");
      int source=revoke?-1:inboxItem(b);
      char *pin=revoke?b:word(&t);
      if (*t || !(native?apsSetPublisher(source,pin,revoke,1):apsSetPolicy(source,pin,revoke)))
        logline(currentUid?"Administrator required":"Publisher change rejected");
      else {
        ++publisherChanges[native];
        stopPackages(0,native);
        logline(revoke?"Publisher revoked":"Publisher pinned");
      }
      return;
    }
    if (eq(a,"rollback") || eq(a,"restore")) {
      if (*t || !apsSwitch(i,eq(a,"restore"))) logline("Version switch rejected");
      else { stopPackages(b,apxRecord((B *)files[i]));logline("Version activated"); }
      return;
    }
#endif
    if (eq(a, "list") || eq(a, "search")) {
      for (int j = 0; j < COUNT; j++)
        if (!hidden(j) && nodes[j].type == (eq(a, "list") ? APP : PKG)) {
          if (nodes[j].type==APP && nodes[j].name[0]=='@') continue;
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
#ifdef APERTUM_NATIVE
      apsVerify(i);
#else
      logline(okPkg(i) ? "CRC and ABI OK / unsigned" : "Invalid package");
#endif
      return;
    }
    if (eq(a, "info") && okPkg(i)) {
      Package *p = (Package *)files[i];
      logline(p->name);
      logline(p->author);
      logline(p->version);
#ifdef APERTUM_NATIVE
      if (p->magic==APX_MAGIC)
        logline(p->rights==AP_RIGHT_SERVICE ? "APX1 / supervised service only" :
                p->rights&AP_RIGHT_CLIENT ? "APX1 / window, keys, user-bound service" :
                p->rights&AP_RIGHT_DOCUMENT ? "APX1 / window, keys, selected document" :
                p->rights&AP_RIGHT_CHANNEL ? "APX1 / window, keys, user-paired channel" :
                p->rights&AP_RIGHT_GRAPHICS ? "APX1 / window, keys, private pixels" :
                p->rights&AP_RIGHT_STATE ? "APX1 / window, keys, private storage" :
                p->rights&AP_RIGHT_IPC ? "APX1 / window, keys, IPC" : "APX1 / window and keys");
      else
#endif
        logline(a1HasIPC(p) ? "A1 / display, keyboard, IPC" : "A1 / display and keyboard");
#ifdef APERTUM_NATIVE
      apsVerify(i);
#else
      logline("Unsigned");
#endif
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
    for (int j = BUILTIN; j < APP_END; j++)
      if (win[j].active && proc[j].pid == decimal(a)) {
        if (eq(cmd, "kill"))
          closeApp(j);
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
