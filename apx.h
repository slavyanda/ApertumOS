#ifndef APERTUM_APX_H
#define APERTUM_APX_H
#include "native/api.h"
// APX1 is a signed desktop application. It shares the 256-byte manifest
// and APS1 envelope with A1, but has a distinct ABI and trust store. The
// native process receives a copy of the APN1 text and constants only.
enum { APX_MAGIC=0x31585041, APX_MACHINE=0x8664, APX_OS=14,
       APX_BASIC=AP_RIGHT_OUTPUT|AP_RIGHT_KEYS|AP_RIGHT_INFO };
static int apxRecord(const B *data) { return apsGet(data)==APX_MAGIC; }
// Printable strings have already passed bounded validation. Reject any
// hidden second value past the terminator, including in the ID field.
static int apxPadding(char *s,U bytes) {
  while (bytes && *s) { --bytes; ++s; }
  while (bytes--) if (*s++) return 0;
  return 1;
}
static int apxVerified(Package *p,U n) {
  if (n<=sizeof *p+16 || n>32768 || p->size!=n || p->magic!=APX_MAGIC ||
      p->arch!=APX_MACHINE || p->minOS!=APX_OS || p->deps || p->count!=n-sizeof *p ||
      (p->rights!=APX_BASIC && p->rights!=(APX_BASIC|AP_RIGHT_IPC) &&
       p->rights!=(APX_BASIC|AP_RIGHT_STATE) && p->rights!=(APX_BASIC|AP_RIGHT_GRAPHICS) &&
       p->rights!=AP_RIGHT_SERVICE && p->rights!=(APX_BASIC|AP_RIGHT_CLIENT) &&
       p->rights!=(APX_BASIC|AP_RIGHT_CHANNEL) && p->rights!=(APX_BASIC|AP_RIGHT_DOCUMENT)) ||
      !packageMetadata(p,n)) return 0;
  if (!apxPadding(p->id,sizeof p->id) || !apxPadding(p->name,sizeof p->name) ||
      !apxPadding(p->author,sizeof p->author) || !apxPadding(p->version,sizeof p->version) ||
      !apxPadding(p->description,sizeof p->description)) return 0;
  for (U j=0;j<sizeof p->reserved;j++) if (p->reserved[j]) return 0;
  const B *image=(const B *)(p+1);
  U code=apsGet(image+4),constants=apsGet(image+8);
  return apsGet(image)==0x314e5041 && !apsGet(image+12) && code &&
         code<=16*4096 && constants<=11*4096 && 16+code+constants==p->count;
}
#endif
