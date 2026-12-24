#ifndef APERTUM_DRAW
#define APERTUM_DRAW
#include "app.h"
#include "surface.h"
static inline ApWord *drawing(ApCall *q) {
  if (call(q,AP_SURFACE_CREATE,0,0,0)!=AP_OK || q->bytes!=sizeof(ApSurface)) return 0;
  const ApSurface *s=(const ApSurface *)q->data;
  if (s->version!=APG_VERSION || s->width!=APG_W || s->height!=APG_H ||
      s->stride!=APG_W || s->page!=APG_PAGE) return 0;
  return (ApWord *)(0xffff800000000000ULL+4096ULL*APG_PAGE);
}
static inline ApWord blit(ApCall *q,ApRect rect) {
  moveBytes(q->data,&rect,sizeof rect);
  return call(q,AP_BLIT,sizeof rect,0,0);
}
#endif
