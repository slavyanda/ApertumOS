#ifndef APERTUM_APS_H
#define APERTUM_APS_H
// APS1 appends a signed trailer after A1 code. Word alignment keeps the
// optional second, independently signed version aligned for the A1 validator.
// Only A1 bytes (never the trailer or the rollback copy) enter user memory.
#include "publisher.h"
#include "apx.h"
enum { APS_EXTRA=16+256+256, APS_MAX=32768+APS_EXTRA };
typedef struct {
  B *bytes;
  U payload,length,revision;
} ApsRecord;
// Validate lengths before using the package's own size. Exactly one
// unsigned record or one / two signed records can occupy a file.
static int apsRead(B *data,U size,ApsRecord *out) {
  if (size<264 || size>2*APS_MAX) return 0;
  U n=apsGet(data+4);
  if (n<264 || n>32768 || n>size) return 0;
  if (apxRecord(data)) {
    if (size==n || !apxVerified((Package *)data,n)) return 0;
  } else if (!verified((Package *)data,n)) return 0;
  if (size==n) { *out=(ApsRecord){data,n,n,0};return 1; }
  U aligned=(n+3)&~3u;
  if (size<aligned+APS_EXTRA) return 0;
  for (U j=n;j<aligned;j++) if (data[j]) return 0;
  B *p=data+aligned;
  U revision=apsGet(p+8);
  if (apsGet(p)!=0x31535041 || apsGet(p+4)!=1 || apsGet(p+12)!=n ||
      !revision || revision>2147483647 || !(p[16]&128) || !(p[271]&1)) return 0;
  *out=(ApsRecord){data,n,aligned+APS_EXTRA,revision};
  return 1;
}
static int apsImport(B *data,U size,int native) {
  ApsRecord r;
  return apsRead(data,size,&r) && r.revision && r.length==size && apxRecord(data)==native;
}
static void apsPublisher(ApsRecord r,B digest[32]) {
  publisherDigest(r.bytes+r.length-512,digest);
}
static int apsSignature(ApsRecord r,const B *pin) {
  return r.revision && r.length>=264+APS_EXTRA && r.length<=APS_MAX &&
         publisherVerify(r.bytes,r.length,pin);
}
static int apsHex(char *s,B out[32]) {
  B candidate[32];
  for (U j=0;j<64;j++) {
    U c=(B)s[j];
    if (c>='0' && c<='9') c-='0';
    else if (c>='a' && c<='f') c=c-'a'+10;
    else return 0;
    if (j&1) candidate[j/2]|=c;
    else candidate[j/2]=c<<4;
  }
  if (s[64]) return 0;
  memcpy(out,candidate,32);
  return 1;
}
#endif
