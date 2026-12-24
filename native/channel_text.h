#ifndef APERTUM_CHANNEL_TEXT
#define APERTUM_CHANNEL_TEXT
#include "channel.h"
// The transport is binary. These two examples agree to exchange one line
// of printable text of at most 48 glyphs and no implicit terminator.
enum { APC_LINE_GLYPHS=48, APC_LINE_BYTES=2*APC_LINE_GLYPHS };
static inline int packetLine(const unsigned char *p,ApWord bytes) {
  if (!bytes || bytes>APC_LINE_BYTES) return 0;
  ApWord count=0;
  for (ApWord i=0;i<bytes;i++) {
    ApWord c=p[i];
    if (++count>APC_LINE_GLYPHS) return 0;
    if (c>=32 && c<127) continue;
    if ((c!=208 && c!=209) || ++i>=bytes) return 0;
    ApWord d=p[i];
    if (c==208 ? !(d==129 || (d>=144 && d<=191)) :
                 !(d==145 || (d>=128 && d<=143))) return 0;
  }
  return 1;
}
static inline void packetUpper(unsigned char *p,ApWord bytes) {
  for (ApWord j=0;j<bytes;j++) {
    if (p[j]>='a' && p[j]<='z') p[j]-=32;
    else if (p[j]==208 && j+1<bytes) {
      if (p[++j]>=176) p[j]-=32;
    } else if (p[j]==209 && j+1<bytes) {
      p[j++]=208;
      p[j]=p[j]==145?129:p[j]+32;
    }
  }
}
#endif
