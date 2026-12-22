// Only the boot disk is eligible. AFS3 writes stay inside its data partition.
#ifndef APERTUM_LIVE
#include "ahci.h"
#endif
enum { BASE = 12288, SLOT = 1024, SECTORS = AOS_BLOCKS };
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
  static B ram[END_RAM - BASE][512];
  if (lba < BASE || lba >= END_RAM || !sectors || sectors > END_RAM - lba ||
      (write && (!mounted || lba < BASE + 4096))) return 0;
  if (write) memcpy(ram[lba - BASE], p, sectors * 512);
  else memcpy(p, ram[lba - BASE], sectors * 512);
  return 1;
#else
  if (!sectors || lba>=SECTORS || sectors>SECTORS-lba ||
      (write && (!mounted || lba<BASE+4096 || lba+sectors>SECTORS-34)))return 0;
  if(bootTransport==DISK_SATA)return sataIO(lba,p,sectors,write);
  if(bootTransport!=DISK_IDE)return 0;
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
#ifndef APERTUM_LIVE
static int checkGpt(B *header,U total,int backup){
  U crc=dword(header+16),here=backup?total-1:1,there=backup?1:total-1;
  memset(header+16,0,4);
  return same(header,"EFI PART",8) && dword(header+8)==65536 && dword(header+12)==92 &&
      checksum(header,92)==crc && qword(header+24)==here && qword(header+32)==there &&
      qword(header+40)==34 && qword(header+48)==total-34 &&
      qword(header+72)==(backup?total-33:2) && dword(header+80)==128 && dword(header+84)==128;
}
static int checkLayout(U total){
  static B a[512],b[512],parts[16384],mirror[16384];
  static const B dataKind[]={0xdb,0x21,0xa8,0x55,0x6b,0x00,0x16,0x4e,
                             0xa4,0xcc,0x14,0x09,0x43,0xe4,0x12,0x34};
  static const B espKind[]={0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,
                            0xba,0x4b,0,0xa0,0xc9,0x3e,0xc9,0x3b};
  if(!transfer(0,a,1,0)||a[510]!=85||a[511]!=170||a[450]!=238||
     dword(a+454)!=1||dword(a+458)!=total-1 ||
     !transfer(1,a,1,0)||!checkGpt(a,total,0)||!transfer(2,parts,32,0)||
     checksum(parts,16384)!=dword(a+88))return 0;
  if(bootTransport==DISK_SATA){
    if(!sataIO(total-1,b,1,0)||!sataIO(total-33,mirror,32,0))return 0;
  }else if(!transfer(total-1,b,1,0)||!transfer(total-33,mirror,32,0))return 0;
  if(!checkGpt(b,total,1)||!same(a+56,b+56,16)||dword(a+88)!=dword(b+88)||
     !same(parts,mirror,16384)||!same(parts,espKind,16)||qword(parts+32)!=2048||
     qword(parts+40)!=10239||!same(parts+128,dataKind,16)||
     qword(parts+160)!=BASE||qword(parts+168)!=SECTORS-34)return 0;
  for(U i=256;i<16384;i++)if(parts[i])return 0;
  return transfer(BASE,a,1,0)&&same(a,"APERTUM-VOLUME43",16);
}
#endif
static int probe() {
#ifdef APERTUM_LIVE
  return 1;
#else
  if(bootTransport==DISK_SATA)return sataProbe() && checkLayout(sataBlocks);
  if(bootTransport!=DISK_IDE)return 0;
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
  return dword(block+120)==SECTORS && checkLayout(SECTORS);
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
