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
  L wake; // Deadline when running, remaining sleep ticks while paused.
  int halted, paused;
  B code[32768];
  char output[6][55];
  U bar[6];
} Process;
static Process proc[APP_END];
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
static void processKey(Process *p, U key) {
  if (!p->paused && !p->halted) p->key = key;
}

static void toggleProcessPause(Process *p) {
  if (p->halted) return;
  if (p->paused)
    p->wake += runtimeClock;
  else
    p->wake = p->wake > runtimeClock ? p->wake - runtimeClock : 0;
  p->paused = !p->paused;
}

static int schedule(void) {
  int dirty = 0;
  for (int a = BUILTIN; a < APP_END; a++) {
    Process *p = proc + a;
    if (!win[a].active || p->halted || p->paused || p->wake > runtimeClock)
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
