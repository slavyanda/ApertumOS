// Both layouts commit the index header last. AFS3 uses fixed banks.
// AFS4 stores each generation's allocation map after its inode array.
enum {
  ROOT = COUNT,
  INBOX = COUNT - 2,
  APPS = COUNT - 1,
  TXT = 1,
  DIR,
  PKG,
  APP,
  BIN,
  A4_STREAM,
  META = BASE + 4096,
  STORE = BASE + 5120,
  DROP = BASE + 2304
};
typedef struct {
  char name[256];
  U parent, type, size, bank, crc, flags;
} Node;
#ifdef APERTUM_USER_MODE
typedef struct { char name[16]; U salt[4]; B verifier[32]; } Account;
typedef struct { U note; B theme,palette,background,options; } Home;
typedef struct { U tag; Account user[4]; B owner[COUNT/4]; Home home[3]; } ProfileHeader;
enum { PROFILE_COUNT=32, PROFILE_EXTRA=448, PROFILE_SECTORS=8 };
typedef struct {
  U tag;
  Account user[PROFILE_COUNT];
  B owner[COUNT];
  Home home[PROFILE_COUNT-1];
  B disabled[PROFILE_COUNT];
  U quota[PROFILE_COUNT];
  U streamMiB[PROFILE_COUNT];
  B reserved[740];
} Profiles;
_Static_assert(sizeof(ProfileHeader)==476 && sizeof(Profiles)==PROFILE_SECTORS*512 &&
               PROFILE_EXTRA+PROFILE_SECTORS<=512, "AID2 profile directory");
#endif
typedef struct {
  U magic, gen, current, theme, speed, ru, batch, crc;
  B palette, background, solid, still;
#ifdef APERTUM_USER_MODE
  ProfileHeader identities;
#else
  B pad[476];
#endif
  Node node[COUNT];
#ifdef APERTUM_USER_MODE
  Profiles profiles; // RAM view. Only AID2 stores it in the extension area.
#endif
} Index;
enum { INDEX_SECTORS=421 };
_Static_assert(__builtin_offsetof(Index,node)+sizeof(Node)*COUNT==INDEX_SECTORS*512,"index");
_Static_assert(STORE + COUNT * 512 < SECTORS - 34, "data bounds");
static Index fs, lastFs, testFs;
#define nodes fs.node
static int trashView;
static int cwd = ROOT, selection, focusList[COUNT], items;
static B changed[COUNT];
#ifdef APERTUM_USER_MODE
#include "profiles.h"
#else
#define privateSlot(i) 0
#define physicalSlot(i) (i)
#define PROFILE_BIT 0u
#endif
#ifdef APERTUM_AFS4
#include "afs4.h"
#endif
// Recycled roots keep their parent. Their descendants stay linked and hidden.
static int under(int i, int root) {
  while (i != ROOT) {
    if (i == root)
      return 1;
    i = nodes[i].parent;
  }
  return 0;
}
static int hidden(int i) {
  while (i != ROOT) {
    if (nodes[i].flags)
      return 1;
    i = nodes[i].parent;
  }
  return 0;
}
static int idByName(int dir, char *s) {
  for (int i = 0; i < COUNT; i++)
    if (nodes[i].type && !nodes[i].flags && nodes[i].parent == (U)dir &&
        eq(nodes[i].name, s))
      return i;
  return -1;
}
static int legal(char *s) {
  int n = length(s);
  if (!n || n > 255 || *s == ' ' || s[n - 1] == ' ' || eq(s, ".") ||
      eq(s, ".."))
    return 0;
  while (*s) {
    B c = *s++;
    if (c >= 32 && c <= 126 && c != '/')
      continue;
    B d = *s++;
    if (c == 208 && (d == 129 || (d >= 144 && d <= 191)))
      continue;
    if (c == 209 && ((d >= 128 && d <= 143) || d == 145))
      continue;
    return 0;
  }
  return 1;
}
static int create(int dir, char *name, int type) {
#ifdef APERTUM_USER_MODE
  if (!profileSpace() || (currentUid && type==A4_STREAM &&
      (!afs4 || fs.profiles.tag!=PROFILE_WIDE || !fs.profiles.streamMiB[currentUid]))) return -1;
#endif
  if (!legal(name) || idByName(dir, name) >= 0)
    return -1;
  for (int i = 1; i < INBOX; i++)
    if (!nodes[i].type && !privateSlot(i)) {
      nodes[i] = (Node){.type = type, .parent = dir};
      copy(nodes[i].name, name);
      memset(files[i], 0, CAP);
      changed[i] = 1;
      return i;
    }
  return -1;
}
#if defined(APERTUM_DESKTOP) || defined(APERTUM_ASYNC)
// Reused inode numbers must not retarget a pending paste or Back action.
// ROOT is a sentinel and gets its own, constant serial.
static U nodeSerial[COUNT+1];
#endif
static void erase(int i) {
#if defined(APERTUM_DESKTOP) || defined(APERTUM_ASYNC)
  nodeSerial[i]++;
#endif
  nodes[i] = (Node){0};
#ifdef APERTUM_AFS4
  a4Now[i] = (A4Range){0};
#endif
  memset(files[i], 0, CAP);
  changed[i] = 0;
}
enum { FILE_ROWS = 8 };
#ifdef APERTUM_DESKTOP
#include "note_state.h"
static int fileShift;
static void clearRange(void);
#endif
static int listed(int i) {
  if (nodes[i].type==APP && nodes[i].name[0]=='@') return 0;
  return nodes[i].type && (trashView ? nodes[i].flags :
          (!nodes[i].flags && nodes[i].parent == (U)cwd));
}
static void listDir() {
#ifdef APERTUM_DESKTOP
  clearRange();
  fileShift = 0;
#endif
  items = 0;
  for (int i = 0; i < COUNT; i++)
    if (listed(i)) focusList[items++] = i;
  selection = clamp(selection, 0, max(0, items - 1));
  page = selection / FILE_ROWS;
}
#ifdef APERTUM_DESKTOP
// Repainting or switching to an inactive window must not move its viewport
// or clear its selection. Invalidate the range if the row mapping changed.
static void refreshList(void) {
  int row = 0;
  for (int i = 0; i < COUNT; i++)
    if (listed(i) && (row >= items || focusList[row++] != i)) {
      listDir();
      return;
    }
  if (row != items) listDir();
}
#endif
static int recycle(int i) {
  if (i <= 0 || i >= INBOX || !nodes[i].type || nodes[i].type == APP ||
      hidden(i) || under(cwd, i))
    return 0;
#ifdef APERTUM_DESKTOP
  noteRecycled(i);
#else
  if (under(file, i)) {
    file = 0;
    pos = 0;
  }
#endif
  nodes[i].flags = 1;
  return 1;
}
static int restore(int i) {
  if (i <= 0 || i >= INBOX || !nodes[i].flags)
    return 0;
  int parent = nodes[i].parent;
  if (hidden(parent) || idByName(parent, nodes[i].name) >= 0)
    return 0;
  nodes[i].flags = 0;
  return 1;
}
static void purge(int i) {
  if (i <= 0 || i >= INBOX || !nodes[i].flags)
    return;
  // Items recycled independently must survive purging their former parent.
  for (int j = 1; j < INBOX; j++)
    if (j != i && nodes[j].flags && under(j, i))
      nodes[j].parent = ROOT;
  B remove[COUNT];
  for (int j = 0; j < COUNT; j++)
    remove[j] = nodes[j].type && under(j, i);
  for (int j = 1; j < INBOX; j++)
    if (remove[j])
      erase(j);
}
static int extent(int i, int bank) { return STORE + (i * 2 + bank) * 256; }
static U indexCrc(Index *s) {
  U old = s->crc;
  s->crc = 0;
  U c = checksum(s, INDEX_SECTORS*512);
#ifdef APERTUM_USER_MODE
  if (s->identities.tag==PROFILE_WIDE) c=crcMore(c,&s->profiles,sizeof s->profiles);
#endif
  s->crc = old;
  return c;
}
static int readIndex(int which) {
  if (!transfer(META + 512 * which, &testFs, 421, 0))
    return -1;
#ifdef APERTUM_USER_MODE
  if (!profileRead(&testFs,which)) return -1;
#endif
  U maxType = BIN;
#ifdef APERTUM_AFS4
  if (afs4) {
    if ((testFs.magic & ~PROFILE_BIT) != A4_MAGIC ||
        !transfer(META+A4_STRIDE*which+A4_MAP, a4Probe, A4_MAP_SECTORS, 0) ||
        crcMore(indexCrc(&testFs), a4Probe, sizeof a4Probe) != testFs.crc ||
        !a4Valid(testFs.node, a4Probe, systemDrive->sectors)) return -1;
#ifdef APERTUM_USER_MODE
    if (!a4ProfileValid(&testFs,a4Probe)) return -1;
#endif
    maxType = A4_STREAM;
  } else
#endif
  {
    if (!testFs.magic && !testFs.gen && !testFs.crc) return 0;
    if ((testFs.magic & ~PROFILE_BIT) != 0x33534641 || indexCrc(&testFs) != testFs.crc) return -1;
  }
  if (testFs.theme > 2 || testFs.speed < 1 || testFs.speed > 2 ||
      testFs.ru > 1 || testFs.current >= COUNT)
    return -1;
#ifdef APERTUM_USER_MODE
  if (!profileValid(&testFs)) return -1;
#endif
  Node *t = testFs.node;
  if (t[0].parent != ROOT || t[INBOX].parent != ROOT ||
      t[APPS].parent != ROOT || t[0].type != TXT ||
      t[testFs.current].type != TXT || t[INBOX].type != DIR ||
      t[APPS].type != DIR)
    return -1;
  for (int i = 0; i < COUNT; i++)
    if (t[i].type) {
      Node a = t[i];
      if (a.type > maxType || a.name[255] || a.flags > 1 ||
          (a.flags && (!i || i >= INBOX || a.type == APP)) || !legal(a.name) ||
          (a.type != A4_STREAM && a.size >= CAP) || a.bank > 1 || a.parent > ROOT)
        return -1;
      int p = a.parent;
      for (int j = 0; p != ROOT; j++) {
        if (j >= COUNT || p >= COUNT || t[p].type != DIR)
          return -1;
        p = t[p].parent;
      }
      if (a.type == DIR) {
        if (a.size)
          return -1;
        continue;
      }
      if (a.type == A4_STREAM) continue;
      if (a.size) {
        U sectors = (a.size+511)/512;
#ifdef APERTUM_AFS4
        if (afs4) {
          if (!blockIO(systemDrive,a4Probe[i].first,sectors,files[i],0)) return -1;
        } else
#endif
        if (!transfer(extent(i, a.bank), files[i], sectors, 0)) return -1;
      }
      files[i][a.size] = 0;
      if (checksum(files[i], a.size) != a.crc)
        return -1;
      if (a.type == TXT)
        for (U j = 0; j < a.size; j++) {
          B b = files[i][j];
          if (!b)
            return -1;
          if (b < 128)
            continue;
          if ((b != 208 && b != 209) || ++j >= a.size ||
              ((B)files[i][j] & 192) != 128)
            return -1;
        }
    }
  return 1;
}
static int syncVolume() {
#ifdef APERTUM_USER_MODE
  if (currentUid<0) return 1; // Login screen. No writer has a session.
#endif
  if (!mounted)
    return 0;
  fs.theme = theme;
#ifdef APERTUM_DESKTOP
  fs.palette = autoTheme ? manualPalette : palette;
#else
  fs.palette = palette;
#endif
  fs.background = background;
  fs.solid = solid;
  fs.still = still;
  fs.speed = speed;
  fs.ru = ru;
  fs.current = file;
  int dirty = 0;
  for (int i = 0; i < COUNT; i++)
    if (changed[i] && nodes[i].type && nodes[i].type != DIR) {
      int id=physicalSlot(i);
      Node *t = nodes + i;
      if (t->type == TXT)
        t->size = length(files[i]);
      if (t->type == A4_STREAM || t->size >= CAP) { ioError=1; return 0; }
      t->crc = checksum(files[i], t->size);
#ifdef APERTUM_AFS4
      if (afs4) {
        U count = (t->size+511)/512;
        memset(files[i]+t->size,0,count*512-t->size);
        if (!a4Reserve(id,t->size) ||
            (count && !blockIO(systemDrive,a4Now[id].first,count,files[i],1))) {
          ioError=1;
          return 0;
        }
        dirty=1;
        continue;
      }
#endif
      t->bank = 1 - lastFs.node[id].bank;
      if (t->size &&
          !transfer(extent(id, t->bank), files[i], (t->size + 511) / 512, 1)) {
        ioError = 1;
        return 0;
      }
      dirty = 1;
    }
  Index *image=&fs;
#ifdef APERTUM_USER_MODE
  if (!dirty && !mirrorProfile && profiled() && sameView()) {
    ioError=0;
    return 1;
  }
  image=profileImage();
  if (!image) { ioError=1; return 0; }
  dirty |= mirrorProfile;
#endif
  if (!dirty && same(image, &lastFs, sizeof fs)) {
#ifdef APERTUM_USER_MODE
    recordView();
#endif
    ioError = 0;
    return 1;
  }
  U extension=image->magic & PROFILE_BIT;
  image->magic = 0x33534641 | extension;
  image->gen = generation + 1;
  image->crc = indexCrc(image);
  int next = slot == 0 ? 1 : 0;
#ifdef APERTUM_AFS4
  if (afs4) {
    image->magic = A4_MAGIC | extension;
    image->crc = crcMore(indexCrc(image),a4Now,sizeof a4Now);
    if (!a4Valid(image->node,a4Now,systemDrive->sectors) ||
#ifdef APERTUM_USER_MODE
        !a4ProfileValid(image,a4Now) ||
#endif
        !transfer(META+A4_STRIDE*next+A4_MAP,a4Now,A4_MAP_SECTORS,1)) {
      ioError=1;
      return 0;
    }
  }
#endif
#ifdef APERTUM_USER_MODE
  if (image->identities.tag==PROFILE_WIDE &&
      !transfer(META+512*next+PROFILE_EXTRA,&image->profiles,PROFILE_SECTORS,1)) {
    ioError=1;
    return 0;
  }
#endif
  if (!transfer(META + 512 * next + 1, image->node, 420, 1) ||
      !transfer(META + 512 * next, image, 1, 1)) {
    ioError = 1;
    return 0;
  }
#ifdef APERTUM_AFS4
  if (afs4) memcpy(a4Last,a4Now,sizeof a4Last);
#endif
  generation = image->gen;
  slot = next;
  memcpy(&lastFs, image, sizeof fs);
#ifdef APERTUM_USER_MODE
  if (image!=&fs) {
    fs.profiles=image->profiles;
    fs.identities=image->identities;
    fs.gen=image->gen;
    fs.magic=image->magic;
    fs.crc=image->crc;
  }
  recordView();
#endif
  memset(changed, 0, COUNT);
  ioError = 0;
  return 1;
}
static void loadVolume() {
  if (!probe()) {
    ioError = 1;
    return;
  }
  int a = readIndex(0);
  U ga = testFs.gen;
  int b = readIndex(1);
  if (a == 1 || b == 1) {
    slot = b == 1 && (a != 1 || (int)(testFs.gen - ga) > 0) ? 1 : 0;
    if (slot == 0 && readIndex(0) != 1) {
      ioError = 1;
      return;
    }
    memcpy(&fs, &testFs, sizeof fs);
#ifdef APERTUM_AFS4
    if (afs4) {
      memcpy(a4Last,a4Probe,sizeof a4Last);
      memcpy(a4Now,a4Probe,sizeof a4Now);
    }
#endif
    memcpy(&lastFs, &fs, sizeof fs);
    mounted = 1;
    recovered = a < 0 || b < 0;
    generation = fs.gen;
    theme = fs.theme;
    palette = fs.palette % 3;
    background = fs.background % 3;
    solid = fs.solid & 1;
    still = fs.still & 1;
    speed = fs.speed;
    ru = fs.ru;
    file = hidden(fs.current) ? 0 : fs.current;
  } else {
    if (a || b) {
      ioError = 1;
      return;
    }
    loadLegacy();
    if (!mounted)
      return;
    for (int i = 0; i < total; i++) {
      nodes[i] = (Node){.type = TXT, .parent = ROOT};
      copy(nodes[i].name, names[i]);
      changed[i] = 1;
    }
    nodes[INBOX] = (Node){"inbox", ROOT, DIR, 0, 0, 0, 0};
    nodes[APPS] = (Node){"apps", ROOT, DIR, 0, 0, 0, 0};
    slot = -1;
    generation = 0;
  }
  pos = length(files[file]);
  listDir();
}
static int resolve(char *path) {
  if (!*path)
    return cwd;
  int d = (*path == '/') ? ROOT : cwd;
  while (*path) {
    if (*path == '/') {
      path++;
      continue;
    }
    char part[256];
    int j = 0;
    while (*path && *path != '/') {
      if (j == 255)
        return -1;
      part[j++] = *path++;
    }
    part[j] = 0;
    if (d != ROOT && nodes[d].type != DIR)
      return -1;
    if (eq(part, ".."))
      d = d == ROOT ? ROOT : nodes[d].parent;
    else if (!eq(part, "."))
      d = idByName(d, part);
    if (d < 0)
      return -1;
  }
  return d;
}
static int directory(int d) {
  return d == ROOT || (d >= 0 && d < COUNT && nodes[d].type == DIR);
}
static void enterDir(int d) {
  trashView = 0;
  cwd = d;
  selection = 0;
  listDir();
}
static void openText(int i) {
#ifdef APERTUM_DESKTOP
  if (!openNoteHere()) return;
  note = (NotePicker){0};
#else
  openapp(NOTE);
#endif
  file = i;
  pos = length(files[i]);
}
static char *word(char **p) {
  while (**p == ' ')
    (*p)++;
  char *s = *p;
  if (**p == '"') {
    s = ++(*p);
    while (**p && **p != '"')
      (*p)++;
    if (**p)
      *(*p)++ = 0;
    while (**p == ' ')
      (*p)++;
    return s;
  }
  while (**p && **p != ' ')
    (*p)++;
  if (**p)
    *(*p)++ = 0;
  return s;
}
static int destination(char *s, char **name) {
  char *sep = 0;
  for (char *p = s; *p; p++)
    if (*p == '/')
      sep = p;
  if (!sep) {
    *name = s;
    return cwd;
  }
  *sep = 0;
  *name = sep + 1;
  return sep == s ? ROOT : resolve(s);
}
static void fullPath(int d) {
  int ids[COUNT], n = 0;
  while (d != ROOT && n < COUNT) {
    ids[n++] = d;
    d = nodes[d].parent;
  }
  char path[260] = "/";
  while (n) {
    char *s = nodes[ids[--n]].name;
    if (length(path) + length(s) > 257) {
      logline(path);
      path[0] = 0;
    }
    copy(path + length(path), s);
    copy(path + length(path), "/");
  }
  logline(path);
}
#ifdef APERTUM_ASYNC
#include "afs_jobs.h"
#endif
static void fsCmd(char *cmd, char *a, char *b, char *rest) {
  int i = resolve(a);
  char *name;
#ifdef APERTUM_AFS4
  if (eq(cmd,"stat") || eq(cmd,"verify")) {
    if (!afs4 || !mounted || i<0 || i>=COUNT || nodes[i].type==DIR) goto fail;
    L bytes=a4Now[physicalSlot(i)].bytes;
    a4Log("Bytes  ",bytes);
    a4Log("LBA    ",a4Now[physicalSlot(i)].first);
    if (eq(cmd,"verify")) {
#ifdef APERTUM_ASYNC
      if (nodes[i].type==A4_STREAM) {
        if (!streamStart(i,-1,0,bytes,0)) goto fail;
        return;
      }
#endif
      logline(a4Stream(i,-1,bytes,0) ? "CRC OK" : "CRC or read error");
    }
    return;
  }
  if (eq(cmd,"mkfile")) {
    L mib=0;
    for (; *b; ++b) {
      if (*b<'0' || *b>'9' || mib>(1ULL<<37)/10) goto fail;
      mib=mib*10+(*b-'0');
    }
    int d=destination(a,&name);
    if (!afs4 || !mounted || !mib || !directory(d) || d==INBOX || d==APPS) goto fail;
#ifdef APERTUM_ASYNC
    if (currentUid && !a4StreamAllowed(mib<<20)) {
      logline("Large file allowance exceeded / quota");
      return;
    }
    if (!streamStart(-1,d,name,mib<<20,*rest)) goto fail;
#else
    int j=create(d,name,A4_STREAM);
    if (j<0) goto fail;
    if (!a4Stream(-1,j,mib<<20,*rest)) { erase(j); goto fail; }
    listDir();
    logline(syncVolume() ? "OK" : "Write failed");
#endif
    return;
  }
#endif
  if (eq(cmd, "pwd")) {
    fullPath(cwd);
    return;
  }
  if (eq(cmd, "ls") && directory(i)) {
    for (int j = 0; j < COUNT; j++)
      if (nodes[j].type && !nodes[j].flags && nodes[j].parent == (U)i) {
        if (nodes[j].type==APP && nodes[j].name[0]=='@') continue;
        char row[260];
        copy(row, nodes[j].type == DIR ? "[D] " : "    ");
        copy(row + 4, nodes[j].name);
        logline(row);
      }
    return;
  }
  if (eq(cmd, "cd") && directory(i)) {
    enterDir(i);
    fullPath(i);
    return;
  }
  if (eq(cmd, "open") && i >= 0 && i < COUNT && nodes[i].type == TXT) {
    openText(i);
    return;
  }
  if (eq(cmd, "mkdir") || eq(cmd, "touch") || eq(cmd, "write") ||
      eq(cmd, "append")) {
    int d = destination(a, &name);
    if (!directory(d) || d == APPS || d == INBOX)
      goto fail;
    if (i < 0)
      i = create(d, name, eq(cmd, "mkdir") ? DIR : TXT);
    else if (eq(cmd, "mkdir") || eq(cmd, "touch"))
      goto fail;
    if (i < 0 || i == ROOT)
      goto fail;
    if (eq(cmd, "write") || eq(cmd, "append")) {
      if (nodes[i].type != TXT)
        goto fail;
      int p = eq(cmd, "append") ? length(files[i]) : 0;
      if (p + length(b) + length(rest) + 2 >= CAP)
        goto fail;
      copy(files[i] + p, b);
      if (*rest) {
        copy(files[i] + length(files[i]), " ");
        copy(files[i] + length(files[i]), rest);
      }
      if (i == file)
        pos = length(files[i]);
      changed[i] = 1;
    }
  } else if (eq(cmd, "rm") || eq(cmd, "rmdir")) {
    if (!*a || i <= 0 || i >= INBOX || i == cwd || nodes[i].type == APP ||
        ((nodes[i].type == DIR) != eq(cmd, "rmdir")))
      goto fail;
    if (!recycle(i))
      goto fail;
  } else if (eq(cmd, "cp") || eq(cmd, "mv") || eq(cmd, "ren")) {
    if (i < 0 || i >= INBOX || !*a || nodes[i].type == APP)
      goto fail;
    int d = destination(b, &name);
    if (!directory(d) || d == APPS || d == INBOX || !legal(name) ||
        idByName(d, name) >= 0)
      goto fail;
    if (eq(cmd, "cp")) {
      if (nodes[i].type == DIR)
        goto fail;
#ifdef APERTUM_ASYNC
      if (nodes[i].type==A4_STREAM) {
        if (currentUid && !a4StreamAllowed(a4Now[physicalSlot(i)].bytes)) {
          logline("Large file allowance exceeded / quota");
          return;
        }
        if (!streamStart(i,d,name,a4Now[physicalSlot(i)].bytes,0)) goto fail;
        return;
      }
#endif
      int j = create(d, name, nodes[i].type);
      if (j < 0)
        goto fail;
#ifdef APERTUM_AFS4
      if (nodes[i].type == A4_STREAM) {
        if (!a4Stream(i,j,a4Now[i].bytes,0)) { erase(j); goto fail; }
      } else
#endif
      {
        nodes[j].size = nodes[i].size;
        memcpy(files[j], files[i], CAP);
      }
    } else {
      if (i == 0)
        goto fail;
      for (int p = d; p != ROOT; p = nodes[p].parent)
        if (p == i)
          goto fail;
      nodes[i].parent = d;
      copy(nodes[i].name, name);
    }
  } else
    goto fail;
  listDir();
  logline(syncVolume() ? "OK" : "Write failed");
  return;
fail:
  logline("Check path, type, space or protected entry.");
}
