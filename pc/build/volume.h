// PC Preview. In RAM for Live, AFS3 in one UEFI file on the installed volume.
enum { BASE = 12288, SLOT = 1024, SECTORS = 524288 };
static int mounted, ioError, recovered, slot = -1;
static U generation;
typedef struct {
  U total, current, theme, speed, ru;
  char names[64][20];
  char files[64][4096];
  B padding[512];
} State;
typedef struct {
  U magic, gen, n, crc, headerCrc;
  B reserved[492];
} Record;
_Static_assert(sizeof(Record) == 512, "record");
_Static_assert(sizeof(State) < (SLOT - 1) * 512, "slot bounds");
static State saved, staging;
static U checksum(const void *data, U n) {
  const B *p = data;
  U c = ~0u;
  while (n--) {
    c ^= *p++;
    for (int i = 0; i < 8; i++)
      c = (c >> 1) ^ (0xedb88320u & -(c & 1));
  }
  return ~c;
}
static int same(const void *a, const void *b, U n) {
  const B *x = a, *y = b;
  while (n--)
    if (*x++ != *y++)
      return 0;
  return 1;
}

static int transfer(U lba, void *p, U sectors, int write) {
  enum { END_RAM = BASE + 5120 + COUNT * 512 };
  _Static_assert((END_RAM-BASE)*512 <= pcSize, "AFS3 extent range");
  if (lba < BASE || lba >= END_RAM || !sectors || sectors > END_RAM - lba ||
      (write && (!mounted || lba < BASE + 4096))) return 0;
  // In Live mode, files[] and fs are authoritative for the whole session.
  // Reads happen only during initialisation, before the first commit.
  // Avoid a second contiguous 195 MiB allocation in the firmware loader.
  if(liveMode) {
    if(!write) {
      if(mounted && lba >= BASE+4096)return 0;
      memset(p,0,(L)sectors*512);
    }
    return 1;
  }
  return pcReadWrite((L)(lba - BASE) * 512, p, (L)sectors * 512, write);
}
static int probe(void) {
  return liveMode || pcData != 0;
}
static U blocks(U count) {
  return (__builtin_offsetof(State, files) + count * 4096 + 511) / 512;
}
static int valid(State *s, U n) {
  if (!s->total || s->total > 64 || s->current >= s->total || s->theme > 2 ||
      s->speed < 1 || s->speed > 2 || s->ru > 1 || blocks(s->total) != n)
    return 0;
  for (U i = 0; i < s->total; i++) {
    if (s->names[i][19] || s->files[i][4096 - 1])
      return 0;
    for (int j = 0; s->files[i][j]; j++) {
      B a = s->files[i][j];
      if (a < 128)
        continue;
      if ((a != 208 && a != 209) || ((B)s->files[i][++j] & 192) != 128)
        return 0;
    }
  }
  return 1;
}
static void loadLegacy() {
  if (!probe()) {
    ioError = 1;
    return;
  }
  int bad = 0;
  for (int i = 0; i < 2; i++) {
    Record r;
    U start = BASE + 1 + i * SLOT;
    if (!transfer(start, &r, 1, 0)) {
      ioError = 1;
      return;
    }
    if (!r.magic && !r.gen && !r.n && !r.crc && !r.headerCrc)
      continue;
    if (r.magic != 0x33525041 || r.headerCrc != checksum(&r, 16) || !r.n ||
        r.n > blocks(64)) {
      bad++;
      continue;
    }
    if (!transfer(start + 1, &staging, r.n, 0)) {
      ioError = 1;
      return;
    }
    if (r.crc != checksum(&staging, r.n * 512) || !valid(&staging, r.n)) {
      bad++;
      continue;
    }
    if (slot < 0 || (int)(r.gen - generation) > 0) {
      memcpy(&saved, &staging, r.n * 512);
      generation = r.gen;
      slot = i;
    }
  }
  if (slot < 0 && bad) {
    ioError = 1;
    return;
  }
  mounted = 1;
  recovered = bad;
  if (slot < 0)
    return;
  total = saved.total;
  file = saved.current;
  page = file / 8;
  theme = saved.theme;
  speed = saved.speed;
  ru = saved.ru;
  memcpy(names, saved.names, sizeof names);
  for (int i = 0; i < total; i++)
    memcpy(files[i], saved.files[i], 4096);
  pos = length(files[file]);
}
