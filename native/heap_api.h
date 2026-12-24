#ifndef APERTUM_HEAP_API
#define APERTUM_HEAP_API
#include "api.h"
// AHM1 returns page indices relative to the application, never physical
// addresses. Zero is neither a page in the arena nor a valid allocation ID.
enum {
  AHM_VERSION=0x314d4841, AHM_PAGE_SIZE=4096, AHM_MAX_PAGES=32768, AHM_REGIONS=128,
  AHM_FIRST=513, AHM_STOP=512*512-1
};
typedef struct { ApWord token,page,pages; } ApMemory;
typedef struct {
  ApWord version,count,reserved,resident,tables,limit,available,faults;
} ApHeapInfo;
_Static_assert(sizeof(ApMemory)==12 && sizeof(ApHeapInfo)==32,"AHM1 layout");
#endif
