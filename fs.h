// AFS3: mirrored metadata plus two 128 KiB extents per inode.
// Write data to the inactive extent first. Commit the new index last.
enum {
  ROOT = COUNT,
  INBOX = COUNT - 2,
  APPS = COUNT - 1,
  TXT = 1,
  DIR,
  PKG,
  APP,
  BIN,
  META = BASE + 4096,
  STORE = BASE + 5120,
  DROP = BASE + 2304
};
typedef struct {
  char name[256];
  U parent, type, size, bank, crc, flags;
} Node;
typedef struct {
  U magic, gen, current, theme, speed, ru, batch, crc;
  B palette, background, solid, still, pad[476];
  Node node[COUNT];
} Index;
_Static_assert(sizeof(Index) == 421 * 512, "index");
_Static_assert(STORE + COUNT * 512 < SECTORS - 34, "data bounds");
static Index fs, lastFs, testFs;
#define nodes fs.node
static int trashView;
static int cwd = ROOT, selection, focusList[COUNT], items;
static B changed[COUNT],virtualNode[COUNT];
static int unixReadOnly(int i){return i>=0 && i<COUNT && virtualNode[i];}
static void unixRefreshVirtual(void);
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
    if (nodes[i].type && !nodes[i].flags && nodes[i].parent == dir &&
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
  if (dir<0 || dir>ROOT || (dir!=ROOT && nodes[dir].type!=DIR) || unixReadOnly(dir) || !legal(name) || idByName(dir, name) >= 0)
    return -1;
  for (int i = 1; i < INBOX; i++)
    if (!nodes[i].type) {
      nodes[i] = (Node){.type = type, .parent = dir};
      copy(nodes[i].name, name);
      memset(files[i], 0, CAP);
      changed[i] = 1;
      return i;
    }
  return -1;
}
static void erase(int i) {
  nodes[i] = (Node){0};
  memset(files[i], 0, CAP);
  changed[i] = 0;
}
static void listDir() {
  items = 0;
  for (int i = 0; i < COUNT; i++)
    if (nodes[i].type &&
        (trashView ? nodes[i].flags
                   : (!nodes[i].flags && nodes[i].parent == cwd)))
      focusList[items++] = i;
  selection = clamp(selection, 0, max(0, items - 1));
  page = selection / 8;
}
static int recycle(int i) {
  if (i <= 0 || i >= INBOX || !nodes[i].type || nodes[i].type == APP ||
      unixReadOnly(i) || hidden(i) || under(cwd, i))
    return 0;
  if (under(file, i)) {
    file = 0;
    pos = 0;
  }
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
  U c = checksum(s, sizeof *s);
  s->crc = old;
  return c;
}
static int readIndex(int which) {
  if (!transfer(META + 512 * which, &testFs, 421, 0))
    return -1;
  if (!testFs.magic && !testFs.gen && !testFs.crc)
    return 0;
  if (testFs.magic != 0x33534641 || indexCrc(&testFs) != testFs.crc ||
      testFs.theme > 2 || testFs.speed < 1 || testFs.speed > 2 ||
      testFs.ru > 1 || testFs.current >= COUNT)
    return -1;
  Node *t = testFs.node;
  if (t[0].parent != ROOT || t[INBOX].parent != ROOT ||
      t[APPS].parent != ROOT || t[0].type != TXT ||
      t[testFs.current].type != TXT || t[INBOX].type != DIR ||
      t[APPS].type != DIR)
    return -1;
  for (int i = 0; i < COUNT; i++)
    if (t[i].type) {
      Node a = t[i];
      if (a.type > BIN || a.name[255] || a.flags > 1 ||
          (a.flags && (!i || i >= INBOX || a.type == APP)) || !legal(a.name) ||
          a.size >= CAP || a.bank > 1 || a.parent > ROOT)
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
      if (a.size &&
          !transfer(extent(i, a.bank), files[i], (a.size + 511) / 512, 0))
        return -1;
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
  if (!mounted)
    return 0;
  fs.theme = theme;
  fs.palette = palette;
  fs.background = background;
  fs.solid = solid;
  fs.still = still;
  fs.speed = speed;
  fs.ru = ru;
  fs.current = unixReadOnly(file)?0:file;
  fs.pad[0]=autoTheme;
  int dirty = 0;
  for (int i = 0; i < COUNT; i++)
    if (changed[i] && nodes[i].type && nodes[i].type != DIR) {
      Node *t = nodes + i;
      if (t->type == TXT)
        t->size = length(files[i]);
      t->crc = checksum(files[i], t->size);
      t->bank = 1 - lastFs.node[i].bank;
      if (t->size &&
          !transfer(extent(i, t->bank), files[i], (t->size + 511) / 512, 1)) {
        ioError = 1;
        return 0;
      }
      dirty = 1;
    }
  // Only persistent inodes enter the mirrored AFS3 indices.
  memcpy(&testFs,&fs,sizeof fs);
  for(int i=0;i<COUNT;i++)if(virtualNode[i])testFs.node[i]=(Node){0};
  if (!dirty && same(&testFs, &lastFs, sizeof fs)) {
    ioError = 0;
    return 1;
  }
  fs.magic = 0x33534641;
  fs.gen = generation + 1;
  testFs.magic=fs.magic;
  testFs.gen=fs.gen;
  fs.crc = testFs.crc = indexCrc(&testFs);
  int next = slot == 0 ? 1 : 0;
  if (!transfer(META + 512 * next + 1, testFs.node, 420, 1) ||
      !transfer(META + 512 * next, &testFs, 1, 1)) {
    ioError = 1;
    return 0;
  }
  generation = fs.gen;
  slot = next;
  memcpy(&lastFs, &testFs, sizeof fs);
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
    memcpy(&lastFs, &fs, sizeof fs);
    mounted = 1;
    recovered = a < 0 || b < 0;
    generation = fs.gen;
    theme = fs.theme;
    autoTheme=fs.pad[0]&1;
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
    nodes[INBOX] = (Node){"inbox", ROOT, DIR};
    nodes[APPS] = (Node){"apps", ROOT, DIR};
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
  if(unixReadOnly(i))unixRefreshVirtual();
  file = i;
  pos = length(files[i]);
  openapp(NOTE);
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
static void fsCmd(char *cmd, char *a, char *b, char *rest) {
  int i = resolve(a);
  char *name;
  if (eq(cmd, "pwd")) {
    fullPath(cwd);
    return;
  }
  if (eq(cmd, "ls") && directory(i)) {
    for (int j = 0; j < COUNT; j++)
      if (nodes[j].type && !nodes[j].flags && nodes[j].parent == i) {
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
      int j = create(d, name, nodes[i].type);
      if (j < 0)
        goto fail;
      nodes[j].size = nodes[i].size;
      memcpy(files[j], files[i], CAP);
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
