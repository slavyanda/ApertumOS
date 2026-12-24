#ifndef APERTUM_SEARCH_API
#define APERTUM_SEARCH_API
#include "api.h"

// APD1 service transactions use a fixed-size exchange page plus immutable
// input at the package VA. The daemon has no filesystem or window handles.
enum {
  APD_VERSION=0x31445041u, APD_INIT=1, APD_SCAN=2, APD_REPLY=0x80000000u,
  APD_NO_MATCH=0, APD_NAME=1, APD_TEXT=2, APD_INPUT=32768, APD_TERM=96,
  APD_IDLE=0, APD_PENDING=1, APD_DONE=2, APD_OFFLINE=3, APD_CHANGED=4
};
typedef struct {
  ApWord version,method,request,pid,uid,bytes,termBytes,nameBytes;
  ApWord result,offset;
  unsigned char term[APD_TERM],name[256];
} ApdQuery;
typedef struct { ApWord match; char name[112]; } ApMatch;
typedef struct {
  ApWord state,count,scanned,total,first;
  ApMatch row[AP_VISIBLE];
} ApSearchPage;

_Static_assert(sizeof(ApdQuery)==392 && sizeof(ApSearchPage)<=AP_TEXT,"search ABI");
#endif
