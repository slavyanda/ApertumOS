// Exercise the Live transfer path with a three-page RAM budget and no IDE.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { COUNT = 768, PAGE_LIMIT = 16*1024*256 };
static B pool[3][4096];
static U allocated;
static void *newPages(U n, U alignment, U limit) {
  assert(n == 1 && alignment == 1 && limit == PAGE_LIMIT);
  return allocated == 3 ? NULL : pool[allocated++];
}

static int total, file, page, theme, speed, ru, pos;
static char names[64][20], files[64][4096];
#define length strlen
#define APERTUM_LIVE
#include "volume.h"

// The same checksum used by AFS3 validates GPT before probing any indexes.
// Supply a valid primary and a damaged backup without a firmware repair pass.
#include "block.h"
static U dword(B *p) { U v; memcpy(&v,p,4); return v; }
static L qword(B *p) { L v; memcpy(&v,p,8); return v; }
#include "gpt_volume.h"
static int headerIO(void *context,U op,L lba,U count,B *data) {
  (void)context;
  assert(op == BLOCK_READ && count == 1 && (lba == 1 || lba == SECTORS-1));
  L values[] = {0, 65536ULL | (92ULL << 32), 0, lba, SECTORS-lba, 34, SECTORS-34,
                1, 0, lba == 1 ? 2 : SECTORS-33, 128ULL | (128ULL << 32), 0};
  memset(data,0,512);
  memcpy(data,values,sizeof values);
  memcpy(data,"EFI PART",8);
  U crc=checksum(data,92);
  memcpy(data+16,&crc,4);
  if (lba > 1) data[16] ^= 1;
  return 1;
}
static void badHeader(void) {
  Drive *d=driveAdd("test",0,headerIO,SECTORS,1);
  assert(!chooseVolume() && !systemDrive && d->reads==2 && !d->writes);
  driveRemove(d);
}

int main(void) {
  badHeader();
  enum { FIRST = BASE + 4096, END = BASE + 5120 + COUNT * 512 };
  B src[512*3], dst[512*5] = {0};
  memset(src, 123, sizeof src);
  assert(!transfer(FIRST, src, 3, 1));
  loadLegacy();
  assert(mounted && !ioError && !allocated);
  assert(!transfer(FIRST-1, src, 3, 1));
  assert(!transfer(BASE-1, dst, 1, 0));
  assert(!transfer(END-1, src, 2, 1));
  assert(!transfer(END, dst, 1, 0));
  assert(!transfer(BASE, dst, ~0u, 0));
  assert(!transfer(BASE, dst, 0, 0));
  memset(dst, 255, sizeof dst);
  assert(transfer(FIRST+6, dst, 5, 0) && !allocated);
  for (U i = 0; i < sizeof dst; i++) assert(!dst[i]);
  assert(transfer(FIRST+7, src, 3, 1) && allocated == 2);
  assert(transfer(FIRST+6, dst, 5, 0));
  for (U i = 0; i < sizeof dst; i++) assert(dst[i] == (i >= 512 && i < 2048 ? 123 : 0));
  assert(transfer(END-1, src, 1, 1) && allocated == 3);
  assert(!transfer(FIRST+16, src, 1, 1));
  src[0] = 77;
  assert(transfer(FIRST+7, src, 3, 1) && transfer(FIRST+7, dst, 3, 0));
  assert(same(src, dst, sizeof src));
  assert(transfer(END-1, dst, 1, 0) && dst[0] == 123);
  puts("PASS sparse Live reads, cross-page writes, bounds and allocation failure");
}
