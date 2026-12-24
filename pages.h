// Physical frames. Only EFI conventional memory becomes available. Two bits
// per frame distinguish a whole allocation from its interior and reserved RAM.
// Single CPU, never called from IRQ handlers. Page indices are 32-bit.
enum { PAGE_BYTES = 4096, PAGE_LIMIT = 16 * 1024 * 256, DMA_TOP = 1 << 20,
       FRAME_RESERVED = 0, FRAME_FREE, FRAME_HEAD, FRAME_TAIL };
static B frameState[PAGE_LIMIT / 4];
static U frameFree, frameTotal, frameCursor, frameEnd;
// Physical commitments for anonymous demand pages. The backing frames
// themselves remain interchangeable until the application first touches them.
static U frameHeld;
static U frameGet(U i) { return (frameState[i / 4] >> ((i % 4) * 2)) & 3; }
static void frameSet(U i, U state) {
  U shift = (i % 4) * 2;
  frameState[i / 4] = (frameState[i / 4] & ~(3u << shift)) | state << shift;
}

typedef struct {
  U type, reserved;
  L base, virt, pages, flags;
} MemoryRange;
_Static_assert(sizeof(MemoryRange) == 40, "EFI memory descriptor prefix");

// Never assume descriptor order, packed stride, or exactly 40 bytes per entry.
static int validMap(const B *map, L length, L stride) {
  if (stride < sizeof(MemoryRange) || !length || length % stride) return 0;
  for (L i = 0; i < length; i += stride) {
    MemoryRange r;
    memcpy(&r, map + i, sizeof r);
    if ((r.base & 4095) || !r.pages || r.pages > ((~0ULL - r.base) >> 12)) return 0;
  }
  return 1;
}

static int framesInit(const B *map, L length, L stride) {
  frameCursor = frameEnd = frameFree = frameTotal = frameHeld = 0;
  memset(frameState, 0, sizeof frameState);
  if (!validMap(map, length, stride)) return 0;
  // A reserved descriptor wins even if a buggy firmware overlaps two ranges.
  for (int pass = 0; pass < 2; pass++) {
    for (L i = 0; i < length; i += stride) {
      MemoryRange r;
      memcpy(&r, map + i, sizeof r);
      int usable = r.type == 7 && !(r.flags & (1ULL << 63));
      if (usable == pass) continue;
      L first = r.base >> 12, end = first + r.pages;
      if (first < 256) first = 256; // low legacy area, including physical null
      if (end > PAGE_LIMIT) end = PAGE_LIMIT;
      for (L j = first; j < end; j++) {
        if (usable && frameGet(j) != FRAME_FREE) {
          frameSet(j, FRAME_FREE);
          frameFree++;
          if (j >= frameEnd) frameEnd = j + 1;
        } else if (!usable && frameGet(j) == FRAME_FREE) {
          frameSet(j, FRAME_RESERVED);
          frameFree--;
        }
      }
    }
  }
  frameTotal = frameFree;
  return frameFree != 0;
}

static U framesIn(U count, U alignment, U floor, U ceiling) {
  if (!count || frameFree < frameHeld || count > frameFree-frameHeld || !alignment || (alignment & (alignment-1)) ||
      alignment > PAGE_LIMIT) return 0;
  if (ceiling > frameEnd) ceiling = frameEnd;
  if (floor >= ceiling || count > ceiling - floor) return 0;
  for (int pass = 0; pass < 2; pass++) {
    U start = pass || frameCursor < floor ? floor : frameCursor;
    U limit = ceiling - count;
    if (pass && frameCursor < limit) limit = frameCursor;
    for (U i = (start + alignment - 1) & ~(alignment - 1); i <= limit;) {
      U n = 0;
      while (n < count && frameGet(i + n) == FRAME_FREE) n++;
      if (n == count) {
        frameSet(i, FRAME_HEAD);
        for (U j = 1; j < count; j++) frameSet(i+j, FRAME_TAIL);
        frameFree -= count;
        frameCursor = i + count;
        return i;
      }
      i = (i + n + alignment) & ~(alignment - 1);
    }
  }
  return 0;
}

static U framesTake(U count, U alignment, U ceiling) {
  return framesIn(count, alignment, 256, ceiling);
}

static int framesRelease(U first) {
  if (first >= frameEnd || frameGet(first) != FRAME_HEAD) return 0;
  U i = first;
  do {
    frameSet(i++, FRAME_FREE);
    frameFree++;
  } while (i < frameEnd && frameGet(i) == FRAME_TAIL);
  if (first < frameCursor) frameCursor = first;
  return 1;
}

static void *newPages(U count, U alignment, U ceiling) {
  U first = framesTake(count, alignment, ceiling);
  if (!first) return 0;
  return memset((void *)((L)first << 12), 0, (L)count << 12);
}

static int dropPages(void *base) {
  L address = (L)base;
  if ((address & 4095) || (address >> 12) >= PAGE_LIMIT) return 0;
  return framesRelease(address >> 12);
}
