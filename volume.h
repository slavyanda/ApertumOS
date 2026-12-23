// Shared AFS transfer path for the native disk drivers and sparse Live volume.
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
// Chained CRC-32 (IEEE) for streaming files and the two-part AFS4 index.
static U crcMore(U previous, const void *data, U n) {
  static U table[256];
  if (!table[1]) for (U j = 0; j < 256; j++) {
    U c = j;
    for (U k=0; k<8; ++k) c = (c>>1) ^ (0xedb88320u & -(c&1));
    table[j] = c;
  }
  const B *p = data;
  U c = ~previous;
  while (n--) c = table[(c ^ *p++) & 255] ^ (c >> 8);
  return ~c;
}
static U checksum(const void *data, U n) { return crcMore(0,data,n); }
#ifdef APERTUM_AFS4
#include "layout4.h"
static int afs4;
#endif
static int same(const void *a, const void *b, U n) {
  const B *x = a, *y = b;
  while (n--)
    if (*x++ != *y++)
      return 0;
  return 1;
}
#ifndef APERTUM_LIVE
#include "gpt_volume.h"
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
static int ideIO(void *context, U op, L lba, U n, B *q) {
  (void)context;
  if (op == BLOCK_FLUSH) {
    out(0x1f7, 0xe7);
    delayATA();
    return ataReady(0);
  }
  int write = op == BLOCK_WRITE;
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
  for (U j = 0; j < n; j++) {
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
  return 1;
}
static void ideDiscover(void) {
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
    return;
  B *q = block;
  L n = 256;
  asm volatile("cld; rep insw" : "+D"(q), "+c"(n) : "d"(0x1f0) : "memory");
  delayATA();
  if (dword(block + 120) == SECTORS)
    driveAdd("IDE", 0, ideIO, SECTORS, 128);
}
#endif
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
  if (afs4) {
    // Only the metadata and host import areas use legacy logical offsets.
    if (lba < BASE || lba >= BASE+A4_POOL || sectors > BASE+A4_POOL-lba ||
        (write && (!mounted || lba < BASE+A4_META ||
                   lba >= BASE+A4_INBOX || sectors > BASE+A4_INBOX-lba))) return 0;
    return blockIO(systemDrive, A4_BASE + (lba-BASE), sectors, p, write);
  }
  U end = BASE + 5120 + COUNT * 512;
  if (write && (!mounted || lba < BASE + 4096 || lba >= end || sectors > end-lba))
    return 0;
  return blockIO(systemDrive, lba, sectors, p, write);
#endif
}
static int probe(void) {
#ifdef APERTUM_LIVE
  return 1;
#else
  if (!systemDrive) ideDiscover();
  if (!chooseVolume()) return 0;
  afs4 = systemDrive->afs4;
  return 1;
#endif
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
