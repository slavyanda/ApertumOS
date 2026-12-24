#ifndef APERTUM_NATIVE_SURFACE
#define APERTUM_NATIVE_SURFACE
#include "native/surface.h"
_Static_assert(APG_PAGE>AP_FILE_PAGE+AP_FILE_LIMIT/4096 &&
               APG_PAGE+APG_PAGES<512 && PAGE_BYTES==4096,"APG1 private range");
typedef struct { U *pixels,*front; } NativeSurface;

static void nativeSurfaceDrop(NativeSurface *s,UserSpace *owner) {
  if (!s->pixels) return;
  for (U j=0;j<APG_PAGES;j++) owner->pt[APG_PAGE+j]=0;
  memset(s->pixels,0,APG_PAGES*PAGE_BYTES);
  memset(s->front,0,APG_PAGES*PAGE_BYTES);
  dropPages(s->pixels);
  dropPages(s->front);
  *s=(NativeSurface){0};
}

static U nativeSurfaceCall(NativeSurface *s,UserSpace *owner,ApCall *q) {
  if (!owner || q->arg[0]) return AP_BAD;
  U bytes=q->bytes;
  q->bytes=0;
  if (q->op==AP_SURFACE_CREATE) {
    if (bytes || s->pixels) return AP_BAD;
    for (U j=0;j<APG_PAGES;j++) if (owner->pt[APG_PAGE+j]) return AP_BAD;
    U *pixels=newPages(APG_PAGES,1,PAGE_LIMIT);
    if (!pixels) return AP_FULL;
    U *front=newPages(APG_PAGES,1,PAGE_LIMIT);
    if (!front) { dropPages(pixels); return AP_FULL; }
    *s=(NativeSurface){pixels,front};
    userMap(owner,APG_PAGE,(B *)pixels,APG_PAGES,nxBit|PTE_WRITE);
    ApSurface info={APG_VERSION,APG_W,APG_H,APG_W,APG_PAGE};
    memcpy(q->data,&info,sizeof info);
    q->bytes=sizeof info;
    return AP_OK;
  }
  if (!s->pixels) return AP_MISSING;
  if (q->op==AP_SURFACE_DROP) {
    if (bytes) return AP_BAD;
    nativeSurfaceDrop(s,owner);
    return AP_OK;
  }
  if (q->op!=AP_BLIT || bytes!=sizeof(ApRect)) return AP_BAD;
  ApRect r;
  memcpy(&r,q->data,sizeof r);
  if (!r.width || !r.height || r.x>=APG_W || r.y>=APG_H ||
      r.width>APG_W-r.x || r.height>APG_H-r.y) return AP_BAD;
  // No AP is in this address space during a commit. Later, the compositor
  // reads only the stable copy. No uncommitted drawing leaks to the screen.
  for (U y=r.y;y<r.y+r.height;y++) {
    U base=y*APG_W+r.x;
    for (U j=0;j<r.width;j++) s->front[base+j]=s->pixels[base+j]&0xffffff;
  }
  return AP_OK;
}
#endif
