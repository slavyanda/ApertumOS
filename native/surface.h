#ifndef APERTUM_SURFACE_ABI
#define APERTUM_SURFACE_ABI
#include "api.h"
// APG1: a private, page-aligned 0x00RRGGBB drawing surface and a synchronous
// rectangle commit. No framebuffer or other window is mapped into the app.
enum {
  APG_VERSION=0x31475041, APG_W=560, APG_H=240, APG_PAGE=144,
  APG_PAGES=(APG_W*APG_H*4+4095)/4096, APG_POINT=0x10000000u
};
typedef struct { ApWord version,width,height,stride,page; } ApSurface;
typedef struct { ApWord x,y,width,height; } ApRect;
_Static_assert(sizeof(ApSurface)==20 && sizeof(ApRect)==16,"APG1 record sizes");
#endif
