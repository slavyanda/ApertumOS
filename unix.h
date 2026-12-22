// Built-in, bounded text streams on AFS3. Commands run in sequence.
// No subprocesses, code evaluation, globbing or environment expansion.
#define GUEST_HOME "/home/guest"
static int homeDir(void) {
  int h = idByName(ROOT, "home");
  return directory(h) ? idByName(h, "guest") : -1;
}
static void unixInit(void) {
  if (!mounted) return;
  char *dirs[] = {"home", "etc", "tmp", "var", "usr"};
  for (int i = 0; i < 5; i++)
    if (idByName(ROOT, dirs[i]) < 0) create(ROOT, dirs[i], DIR);
  int h = idByName(ROOT, "home");
  if (directory(h) && homeDir() < 0) create(h, "guest", DIR);
  if (directory(homeDir())) enterDir(homeDir());
}

typedef struct {
  char *arg[64], *src, *dst;
  int argc, append, pipe;
  char arena[LINE + 66 * sizeof(GUEST_HOME)];
} ShStage;
static ShStage sh;
static char streams[2][CAP];
static int oldDir = -1;
static int shFail(char *msg) { logline(msg); return 1; }
static int shSpace(char c) { return c == ' ' || c == '\t'; }
static int shMeta(char c) { return c == '|' || c == '>' || c == '<'; }

// Parse words into a separate arena, preserving quoted empty arguments.
// The input is at most LINE-1 bytes, with up to 65 home expansions.
static char *shParse(char **inputPtr) {
  char *p = *inputPtr, *w = sh.arena;
  sh.argc = sh.append = sh.pipe = 0;
  sh.src = sh.dst = 0;
  for (;;) {
    while (shSpace(*p)) p++;
    if (!*p || *p == '|') {
      if (!sh.argc) return "sh: missing command";
      if (*p) { sh.pipe = 1; p++; }
      *inputPtr = p;
      return 0;
    }
    int op = 0;
    if (*p == '<' || *p == '>') {
      op = *p++;
      if (op == '>' && *p == '>') { sh.append = 1; p++; }
      if ((op == '<' && sh.src) || (op == '>' && sh.dst))
        return "sh: duplicate redirection";
      while (shSpace(*p)) p++;
      if (!*p || shMeta(*p)) return "sh: missing redirection path";
    } else if (sh.argc == 63) return "sh: too many arguments";
    char *start = w;
    int quote = 0;
    if (*p == '~' && (!p[1] || p[1] == '/' || shSpace(p[1]) || shMeta(p[1]))) {
      copy(w, GUEST_HOME);
      w += sizeof(GUEST_HOME) - 1;
      p++;
    }
    while (*p) {
      if (!quote && (shSpace(*p) || shMeta(*p))) break;
      if (!quote && (*p == 34 || *p == 39)) { quote = *p++; continue; }
      if (quote && *p == quote) { quote = 0; p++; continue; }
      if (*p == 92 && quote != 39 && (!quote || p[1] == 34 || p[1] == 92)) {
        if (!*++p) return "sh: unfinished escape";
      }
      *w++ = *p++;
    }
    if (quote) return "sh: close the quote first";
    *w++ = 0;
    if (op && !*start) return "sh: empty redirection path";
    if (op == '<') sh.src = start;
    else if (op == '>') sh.dst = start;
    else sh.arg[sh.argc++] = start;
  }
}

static int shText(char *path) {
  if (!*path || path[length(path)-1] == '/') return -1;
  int i = resolve(path);
  return i >= 0 && i < COUNT && nodes[i].type == TXT ? i : -1;
}
static int shWritable(int d) {
  return directory(d) && d != APPS && d != INBOX && !unixReadOnly(d);
}
static int shMayCreate(char *path) {
  char *leaf, *slash = 0;
  for (char *p = path; *p; p++) if (*p == '/') slash = p;
  int parent = destination(path,&leaf);
  if (slash) *slash = '/';
  return shWritable(parent);
}

// Resolve and validate the target only after all filters have succeeded.
// Keep a copy to roll back in-memory edits on an AFS3 sync error.
static int shSave(char *dest, char *outText, int append) {
  static char backup[CAP];
  if (!mounted) return shFail("sh: no writable volume");
  char *name;
  int d = destination(dest, &name);
  if (d >= 0 && d == idByName(ROOT,"dev") && unixReadOnly(d) && eq(name,"null")) return 1;
  if (!shWritable(d) || !legal(name)) return shFail("sh: invalid or protected path");
  int i = idByName(d, name), fresh = i < 0;
  if (!fresh && (unixReadOnly(i) || nodes[i].type != TXT)) return shFail("sh: target is not a text file");
  int offset = append && !fresh ? length(files[i]) : 0;
  if (offset + length(outText) >= CAP) return shFail("sh: file too large");
  if (fresh) i = create(d, name, TXT);
  if (i < 0) return shFail("sh: volume full");
  Node old = nodes[i];
  B wasDirty = changed[i];
  if (!fresh) copy(backup, files[i]);
  copy(files[i] + offset, outText);
  changed[i] = 1;
  if (!syncVolume()) {
    if (fresh) erase(i);
    else { nodes[i] = old; copy(files[i], backup); changed[i] = wasDirty; }
    return shFail("sh: write failed, check volume");
  }
  if (file == i) pos = length(files[i]);
  listDir();
  return 1;
}

static int shFs(char *cmd, int n, char **av) {
  if (eq(cmd, "cd")) {
    if (n > 2 || (n == 2 && !*av[1])) return shFail("usage: cd [path | -]");
    int d = n == 1 ? homeDir() : eq(av[1], "-") ? oldDir : resolve(av[1]);
    if (!directory(d) || hidden(d)) return shFail("cd: directory not found");
    oldDir = cwd;
    form = 0;
    pkgView = -1;
    enterDir(d);
    return 1;
  }
  if (n < 2 || !*av[1]) return shFail("sh: supply a path");
  char *a = av[1];
  int i = resolve(a);
  if (eq(cmd, "open")) {
    if (n != 2) return shFail("usage: open path");
    if (directory(i)) {
      form = 0;
      pkgView = -1;
      enterDir(i);
      openapp(FILES);
    } else if (shText(a) >= 0) openText(i);
    else return shFail("open: expected folder or text file");
    return 1;
  }
  if (!mounted) return shFail("sh: no writable volume");
  if (eq(cmd, "write") || eq(cmd, "append")) {
    char *s = streams[0];
    for (int j = 2; j < n; j++) {
      if (j > 2) *s++ = ' ';
      copy(s, av[j]);
      s += length(av[j]);
    }
    *s = 0;
    return shSave(a, streams[0], eq(cmd, "append"));
  }
  if (eq(cmd, "mkdir") || eq(cmd, "touch")) {
    if (n != 2) return shFail("sh: expected a single path");
    if (eq(cmd, "touch") && shText(a) >= 0) return 1;
    if (i >= 0) return shFail("sh: already exists");
    if (!shMayCreate(a)) return shFail("sh: invalid or protected path");
  } else if (eq(cmd, "rm") || eq(cmd, "rmdir")) {
    if (n != 2) return shFail("sh: expected a single path");
    if (i < 0) return shFail("sh: path not found");
    if (unixReadOnly(i)) return shFail("sh: read-only path");
    if (directory(i) != eq(cmd, "rmdir")) return shFail("sh: wrong type for rm or rmdir");
    if (directory(i)) {
      for (int j = 0; j < COUNT; j++)
        if (nodes[j].type && !nodes[j].flags && nodes[j].parent == i)
          return shFail("rmdir: directory not empty");
    } else if (a[length(a)-1] == '/') return shFail("rm: not a directory");
  } else {
    if (n != 3 || !*av[2]) return shFail("sh: expected source and destination");
    if (i < 0 || i >= INBOX || (!eq(cmd,"cp") && unixReadOnly(i)))
      return shFail("sh: missing or protected source");
    int d = resolve(av[2]);
    if (directory(d) && !eq(cmd, "ren")) {
      static char path[LINE + 300];
      copy(path, av[2]);
      copy(path + length(path), "/");
      copy(path + length(path), nodes[i].name);
      av[2] = path;
    }
    if (!shMayCreate(av[2])) return shFail("sh: invalid or protected path");
    if (resolve(av[2]) >= 0) return shFail("sh: target already exists");
  }
  // Delegate changes to the same protected AFS3 operations as the file manager.
  fsCmd(cmd, a, n > 2 ? av[2] : "", "");
  return 1;
}

typedef struct { char *data; int used; } ShBuf;
static int shEmit(ShBuf *o, char *src, int len) {
  if (len >= CAP - o->used) return 0;
  memcpy(o->data + o->used, src, len);
  o->used += len;
  o->data[o->used] = 0;
  return 1;
}
#define SH_BYTES(s,n) do { if (!shEmit(o,(s),(n))) return "sh: output exceeds AFS3 limit"; } while(0)
#define SH_PUT(s) do { char *part_ = (s); SH_BYTES(part_,length(part_)); } while(0)

// Lines are sorted by byte order. The scratch space is bounded even when
// the whole stream consists of blank lines. No recursion on the boot stack.
static int shCompare(char *a, char *b) {
  while (*a && *a != 10 && *a == *b) { a++; b++; }
  return (!*a || *a == 10 ? -1 : (B)*a) - (!*b || *b == 10 ? -1 : (B)*b);
}
static char *shOrder(ShBuf *o, char *s, int sorting, int reverse, int unique, int counts) {
  static int offsets[2][CAP];
  int *a = offsets[0], *b = offsets[1], n = 0;
  for (int i = 0; s[i]; i++) if (!i || s[i-1] == 10) a[n++] = i;
  if (sorting) for (int stride = 1; stride < n; stride *= 2) {
    for (int j = 0; j < n; j += 2*stride) {
      int p = j, m = min(n, j+stride), q = m, end = min(n, m+stride);
      for (int k = j; k < end; k++) {
        if (q == end || (p < m && shCompare(s+a[p],s+a[q]) * (reverse ? -1 : 1) <= 0))
          b[k] = a[p++];
        else b[k] = a[q++];
      }
    }
    int *t = a; a = b; b = t;
  }
  for (int i = 0; i < n;) {
    char *lineStart = s + a[i++];
    int matches = 1;
    if (unique) while (i < n && !shCompare(lineStart, s + a[i])) { i++; matches++; }
    if (counts) { SH_PUT(num(matches)); SH_PUT(" "); }
    int len = 0;
    while (lineStart[len] && lineStart[len] != 10) len++;
    SH_BYTES(lineStart, len);
    SH_PUT("\n");
  }
  return 0;
}

static char *shFilter(ShBuf *o, char *inputText) {
  char **av = sh.arg, *cmd = av[0], *pattern = 0;
  int n = sh.argc, start = 1, limit = 10;
  int grep = eq(cmd, "grep"), wc = eq(cmd, "wc");
  int sort = eq(cmd, "sort"), uniq = eq(cmd, "uniq"), head = eq(cmd, "head");
  int invert=0, insensitive=0, numbered=0, reverse=0, unique=uniq, counts=0;
  int lines=0, words=0, bytes=0;
  while (start < n && av[start][0] == '-' && av[start][1]) {
    char *p = av[start++];
    if (eq(p, "--")) break;
    if ((head || eq(cmd,"tail")) && eq(p,"-n")) {
      if (start >= n || (limit = decimal(av[start++])) < 0)
        return "sh: -n expects a nonnegative count";
      continue;
    }
    for (p++; *p; p++) {
      if (grep && *p == 'v') invert = 1;
      else if (grep && *p == 'i') insensitive = 1;
      else if (grep && *p == 'n') numbered = 1;
      else if (wc && *p == 'l') lines = 1;
      else if (wc && *p == 'w') words = 1;
      else if (wc && *p == 'c') bytes = 1;
      else if (sort && *p == 'r') reverse = 1;
      else if (sort && *p == 'u') unique = 1;
      else if (uniq && *p == 'c') counts = 1;
      else return "sh: unknown option, use -- before a file starting with -";
    }
  }
  if (grep) {
    if (start == n) return "usage: grep [-ivn] text [file]";
    pattern = av[start++];
  }
  if (start < n) {
    static char joined[CAP];
    ShBuf combined = {joined,0};
    joined[0] = 0;
    for (; start < n; start++) {
      char *s;
      if (eq(av[start], "-") && inputText) s = inputText;
      else {
        int i = shText(av[start]);
        if (i < 0) return "sh: text file not found";
        s = files[i];
      }
      if (!shEmit(&combined, s, length(s))) return "sh: input exceeds AFS3 limit";
    }
    inputText = joined;
  }
  if (!inputText) return "sh: supply a file or pipe data with | or <";
  if (eq(cmd, "cat")) { SH_PUT(inputText); return 0; }
  if (sort || uniq) return shOrder(o,inputText,sort,reverse,unique,counts);
  if (wc) {
    int l=0,w=0,c=0,space=1;
    while (inputText[c]) {
      int ch = (B)inputText[c++];
      l += ch == 10;
      if (ch > 32 && space) w++;
      space = ch <= 32;
    }
    if (!lines && !words && !bytes) lines = words = bytes = 1;
    if (lines) SH_PUT(num(l));
    if (words) { if (lines) SH_PUT(" "); SH_PUT(num(w)); }
    if (bytes) { if (lines || words) SH_PUT(" "); SH_PUT(num(c)); }
    SH_PUT("\n");
    return 0;
  }
  int skip = 0;
  if (eq(cmd,"tail")) {
    for (char *p = inputText; *p; p++) skip += *p == 10 || !p[1];
    skip -= limit;
  }
  int idx = 0, m = grep ? length(pattern) : 0;
  while (*inputText) {
    char *s = inputText;
    while (*inputText && *inputText != 10) inputText++;
    int len = inputText - s;
    if (*inputText) inputText++;
    int ok = head ? idx < limit : idx >= skip;
    if (grep) {
      ok = !m;
      for (int i = 0; !ok && i + m <= len; i++) {
        if (!insensitive) ok = s[i] == pattern[0] && !memcmp(s+i,pattern,m);
        else {
          int j = 0;
          while (j < m && foldByte((B *)s,i+j) == foldByte((B *)pattern,j)) j++;
          ok = j == m;
        }
      }
      ok ^= invert;
    }
    idx++;
    if (ok) {
      if (numbered) { SH_PUT(num(idx)); SH_PUT(":"); }
      SH_BYTES(s,inputText-s);
      if (grep && inputText-s == len) SH_PUT("\n");
    }
  }
  return 0;
}

static char shUnavailable[] = "sh: command unavailable in a pipeline";
static char *shProduce(ShBuf *o, char *inputText) {
  char **av = sh.arg, *cmd = av[0];
  int n = sh.argc;
  if (eq(cmd, "echo")) {
    int newline = n < 2 || !eq(av[1], "-n");
    int start = newline ? 1 : 2;
    for (int i = start; i < n; i++) {
      if (i > start) SH_PUT(" ");
      SH_PUT(av[i]);
    }
    if (newline) SH_PUT("\n");
  } else if (eq(cmd,"ps")) {
    if(n!=1)return "usage: ps";
    SH_PUT("PID STATE PRIO COMMAND\n");
    for(int a=BUILTIN;a<N;a++)if(win[a].active){
      Process *p=proc+a;
      char pidbuf[16];unsignedStr(pidbuf,p->pid);SH_PUT(pidbuf);
      SH_PUT(p->halted?" FAULT ":p->stopped?" STOP ":p->wake>runtimeClock?" SLEEP ":" READY ");
      SH_PUT(num(p->priority));SH_PUT(" ");SH_PUT(title[a]);SH_PUT("\n");
    }
  } else if (eq(cmd, "uname")) {
    if (n == 1 || (n == 2 && eq(av[1], "-a"))) SH_PUT("ApertumOS 0.7.0.3-prev x86_64\n");
    else if (n == 2 && eq(av[1], "-m")) SH_PUT("x86_64\n");
    else if (n == 2 && eq(av[1], "-r")) SH_PUT("0.7.0.3-prev\n");
    else return "usage: uname [-a | -m | -r]";
  } else if (eq(cmd, "id")) {
    if (n == 1) SH_PUT("uid=1000(guest) gid=1000(guest) groups=1000(guest)\n");
    else if (n == 2 && (eq(av[1], "-u") || eq(av[1], "-g"))) SH_PUT("1000\n");
    else return "usage: id [-u | -g]";
  } else if (eq(cmd, "whoami")) {
    if (n != 1) return "usage: whoami";
    SH_PUT("guest\n");
  } else if (eq(cmd, "pwd")) {
    if (n != 1) return "usage: pwd";
    static int chain[COUNT];
    int d = cwd, k = 0;
    while (d != ROOT && k < COUNT) { chain[k++] = d; d = nodes[d].parent; }
    SH_PUT("/");
    while (k) { SH_PUT(nodes[chain[--k]].name); if (k) SH_PUT("/"); }
    SH_PUT("\n");
  } else if (eq(cmd,"ls")) {
    int all = n > 1 && eq(av[1],"-a"), start = all ? 2 : 1;
    if (n > start+1) return "usage: ls [-a] [path]";
    int d = n == start ? cwd : resolve(av[start]);
    if (d < 0) return "ls: path not found";
    if (!directory(d)) { SH_PUT(nodes[d].name); SH_PUT("\n"); return 0; }
    for (int j = 0; j < COUNT; j++)
      if (nodes[j].type && nodes[j].parent == d && !nodes[j].flags &&
          (all || nodes[j].name[0] != '.')) {
        SH_PUT(nodes[j].name);
        if (directory(j)) SH_PUT("/");
        SH_PUT("\n");
      }
  } else if (eq(cmd,"cat") || eq(cmd,"grep") || eq(cmd,"wc") ||
             eq(cmd,"head") || eq(cmd,"tail") || eq(cmd,"sort") || eq(cmd,"uniq"))
    return shFilter(o,inputText);
  else return shUnavailable;
  return 0;
}
#undef SH_BYTES
#undef SH_PUT

static int unixRun(char *src) {
  unixRefreshVirtual();
  if (length(src) >= LINE) return shFail("sh: command too long");
  char *p = src, *inputText = 0;
  int stage = 0;
  for (;;) {
    char *err = shParse(&p);
    if (err) return shFail(err);
    char *cmd = sh.arg[0];
    if (sh.src && stage) return shFail("sh: place < in the first command");
    if (sh.dst && sh.pipe) return shFail("sh: place > in the last command");
    if (sh.src) {
      int i = shText(sh.src);
      if (i < 0) return shFail("sh: input text file not found");
      inputText = files[i];
    }
    int simple = !stage && !sh.pipe && !sh.dst && !sh.src;
    if (eq(cmd,"cd") || eq(cmd,"mkdir") || eq(cmd,"touch") || eq(cmd,"open") ||
        eq(cmd,"rm") || eq(cmd,"rmdir") || eq(cmd,"cp") || eq(cmd,"mv") ||
        eq(cmd,"ren") || eq(cmd,"write") || eq(cmd,"append")) {
      if (!simple) return shFail("sh: file actions must be run separately");
      return shFs(cmd,sh.argc,sh.arg);
    }
    ShBuf result = {streams[stage & 1], 0};
    result.data[0] = 0;
    err = shProduce(&result,inputText);
    if (err) {
      if (simple && err == shUnavailable) {
        // Only pass plain command names to legacy app/network dispatch.
        // Its older tokenizer treats a closing quote as a word boundary.
        char *raw = src;
        while (*raw == ' ') raw++;
        int len = length(cmd);
        if (!len || length(raw) < len || memcmp(raw,cmd,len) ||
            (raw[len] && raw[len] != ' '))
          return shFail("sh: unknown command, type help");
        return 0;
      }
      return shFail(err);
    }
    if (sh.pipe) { inputText = result.data; stage++; continue; }
    if (sh.dst) return shSave(sh.dst,result.data,sh.append);
    char *s = result.data;
    while (*s) {
      char *begin = s;
      while (*s && *s != 10) s++;
      if (*s) *s++ = 0;
      logline(begin);
    }
    return 1;
  }
}
