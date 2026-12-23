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

static B in(U port) { (void)port; abort(); }
static void out(U port, B value) { (void)port; (void)value; abort(); }
static U dword(B *p) { (void)p; abort(); }
static L qword(B *p) { (void)p; abort(); }
static int total, file, page, theme, speed, ru, pos;
static char names[64][20], files[64][4096];
#define length strlen
#define APERTUM_LIVE
#include "volume.h"

int main(void) {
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
  assert(!memcmp(src, dst, sizeof src));
  assert(transfer(END-1, dst, 1, 0) && dst[0] == 123);
  puts("PASS sparse Live reads, cross-page writes, bounds and allocation failure");
}
