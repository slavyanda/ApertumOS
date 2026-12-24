// Feed arbitrary EFI descriptor layouts to the same code used after handoff.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#if defined(__linux__) && defined(__x86_64__)
#include <sys/mman.h>
#endif
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "pages.h"

typedef struct { MemoryRange r; L padding; } Descriptor;
#define RANGE(t,i,n) { .r = { .type=t, .base=(L)(i)<<12, .pages=n } }
#define INIT(array) framesInit((const B *)(array), sizeof(array), sizeof(Descriptor))

int main(void) {
  Descriptor map[] = {
    RANGE(7, DMA_TOP, 7), RANGE(2, 261, 1), RANGE(7, 0, 266),
    RANGE(7, 256, 3), RANGE(7, PAGE_LIMIT-1, 200),
    RANGE(7, 259, 1), RANGE(7, PAGE_LIMIT+12, 3)
  };
  map[5].r.flags = 1ULL << 63;
  assert(INIT(map));
  assert(frameTotal == 16 && frameFree == 16 && frameEnd == PAGE_LIMIT);
  assert(!framesTake(0, 1, DMA_TOP) && !framesTake(1, 0, DMA_TOP));
  assert(!framesTake(1, 3, DMA_TOP) && !framesTake(1, PAGE_LIMIT+1, DMA_TOP));
  assert(!framesTake(~0u, 1, DMA_TOP) && !framesTake(3, 1, 2));
  assert(!framesTake(5, 1, DMA_TOP)); // no contiguous run
  assert(framesTake(3, 4, DMA_TOP) == 256);
  assert(!framesRelease(257) && !framesRelease(261) && !framesRelease(PAGE_LIMIT));
  assert(!dropPages((void *)((256ULL << 12) + 1)));
  assert(!framesIn(2, 1, DMA_TOP+6, PAGE_LIMIT));
  assert(framesIn(7, 8, DMA_TOP, ~0u) == DMA_TOP);
  assert(framesTake(4, 1, DMA_TOP) == 262); // wrap to a lower ceiling
  assert(framesTake(1, 1, DMA_TOP) == 260);
  assert(!framesTake(1, 1, DMA_TOP));
  assert(framesTake(1, 1, PAGE_LIMIT) == PAGE_LIMIT-1);
  assert(!frameFree && !framesTake(1, 1, PAGE_LIMIT));
  assert(framesRelease(256) && !framesRelease(256) && frameFree == 3);
  assert(framesRelease(260) && framesRelease(262) && framesRelease(DMA_TOP));
  assert(framesRelease(PAGE_LIMIT-1) && frameFree == frameTotal);
  assert(!validMap((const B *)map, sizeof map, 0));
  assert(!validMap((const B *)map, sizeof map-1, sizeof map[0]));
  assert(!validMap((const B *)map, sizeof map, 16));
  map[1].r.base++;
  assert(!INIT(map) && !frameFree);
  map[1].r.base = 0;
  map[1].r.pages = ~0ULL;
  assert(!INIT(map));
  map[1].r.pages = 0;
  assert(!INIT(map));
#if defined(__linux__) && defined(__x86_64__)
  size_t len = 128 * PAGE_BYTES;
  B *region = mmap(NULL, len, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT, -1, 0);
  assert(region != MAP_FAILED);
  Descriptor ram[] = { RANGE(7, (L)region >> 12, 128) };
  assert(INIT(ram));
  frameHeld=124;
  assert(!framesTake(5,1,DMA_TOP));
  U granted=framesTake(4,1,DMA_TOP);
  assert(granted && frameFree==frameHeld && !framesTake(1,1,DMA_TOP));
  assert(framesRelease(granted));
  frameHeld=0;
  memset(region, 0xff, len);
  B *p = newPages(4, 4, DMA_TOP);
  assert(p && !((L)p & 16383) && frameFree == 124);
  for (U i = 0; i < 4*PAGE_BYTES; ++i) assert(!p[i]);
  p[0] = 123;
  assert(dropPages(p) && newPages(4, 4, DMA_TOP) == p && !p[0]);
  assert(dropPages(p) && frameFree == 128);
  assert(!munmap(region, len));
#else
  (void)newPages;
#endif
  puts("PASS EFI ranges, reservations, alignment, DMA limits, exhaustion and release");
}
