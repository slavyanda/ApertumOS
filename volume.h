// Primary IDE master, ATA PIO 28. AFS3 writes only. AFS1 is read-only for
// migration.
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
static int ataReady(int data) {
  for (int i = 0; i < 1000000; i++) {
    B s = in(0x1f7);
    if (!s || s == 255)
      return 0;
    if (s & 128)
      continue;
    if (s & 33)
      return 0;
    if (!!(s & 8) == data)
      return 1;
  }
  return 0;
}
static void delayATA() {
  for (int i = 0; i < 4; i++)
    in(0x3f6);
}
static int transfer(U lba, void *p, U sectors, int write) {
#ifdef APERTUM_LIVE
  // Only the AFS region exists. No IDE access in the Live build.
  enum { END_RAM = BASE + 5120 + COUNT * 512 };
  static B *blocks[(END_RAM - BASE + 7) / 8];
  if (lba < BASE || lba >= END_RAM || !sectors || sectors > END_RAM - lba ||
      (write && (!mounted || lba < BASE + 4096))) return 0;
  B *bytes = p;
  for (U sector = lba - BASE; sectors; ) {
    U index = sector / 8, offset = sector % 8;
    U n = sectors < 8 - offset ? sectors : 8 - offset;
    if (write && !blocks[index]) {
      blocks[index] = newPages(1, 1, PAGE_LIMIT);
      if (!blocks[index]) return 0;
    }
    if (!blocks[index]) memset(bytes, 0, n * 512);
    else if (write) memcpy(blocks[index] + offset * 512, bytes, n * 512);
    else memcpy(bytes, blocks[index] + offset * 512, n * 512);
    sector += n;
    sectors -= n;
    bytes += n * 512;
  }
  return 1;
#else
  if (write && (!mounted || lba < BASE + 4096 || lba + sectors > SECTORS - 34))
    return 0;
  B *q = p;
  while (sectors) {
    int n = min(128, sectors);
    if (!ataReady(0))
      return 0;
    out(0x1f6, 0xe0 | (lba >> 24));
    delayATA();
    out(0x1f2, n);
    out(0x1f3, lba);
    out(0x1f4, lba >> 8);
    out(0x1f5, lba >> 16);
    out(0x1f7, write ? 0x30 : 0x20);
    delayATA();
    for (int j = 0; j < n; j++) {
      if (!ataReady(1))
        return 0;
      L words = 256;
      if (write)
        asm volatile("cld; rep outsw"
                     : "+S"(q), "+c"(words)
                     : "d"(0x1f0)
                     : "memory");
      else
        asm volatile("cld; rep insw"
                     : "+D"(q), "+c"(words)
                     : "d"(0x1f0)
                     : "memory");
      delayATA();
    }
    if (!ataReady(0))
      return 0;
    sectors -= n;
    lba += n;
  }
  if (write) {
    out(0x1f7, 0xe7);
    delayATA();
    return ataReady(0);
  }
  return 1;
#endif
}
static int probe() {
#ifdef APERTUM_LIVE
  return 1;
#endif
  B block[512];
  out(0x3f6, 2);
  out(0x1f6, 0xa0);
  delayATA();
  out(0x1f2, 0);
  out(0x1f3, 0);
  out(0x1f4, 0);
  out(0x1f5, 0);
  out(0x1f7, 0xec);
  delayATA();
  if (!ataReady(1))
    return 0;
  B *q = block;
  L n = 256;
  asm volatile("cld; rep insw" : "+D"(q), "+c"(n) : "d"(0x1f0) : "memory");
  delayATA();
  static const B kind[] = {0xdb, 0x21, 0xa8, 0x55, 0x6b, 0x00, 0x16, 0x4e,
                           0xa4, 0xcc, 0x14, 0x09, 0x43, 0xe4, 0x12, 0x34};
  return dword(block + 120) == SECTORS && transfer(1, block, 1, 0) &&
         same(block, "EFI PART", 8) && transfer(2, block, 1, 0) &&
         same(block + 128, kind, 16) && qword(block + 160) == BASE &&
         qword(block + 168) == SECTORS - 34 && transfer(BASE, block, 1, 0) &&
         same(block, "APERTUM-VOLUME43", 16);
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
