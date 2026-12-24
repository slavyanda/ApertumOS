#ifndef APERTUM_UNIT_ABI
#define APERTUM_UNIT_ABI
#include "api.h"
// ASU1 is the only gate available to a headless, supervised process.
// After READY and after every REPLY, the process is asleep until it
// receives a REQUEST. It never supplies a recipient, pointer or PID.
enum { ASU_VERSION=0x31555341, ASU_READY=1, ASU_REQUEST, ASU_REPLY,
       ASU_SUCCESS=0, ASU_INVALID=1, ASU_REJECTED=2, AP_UNIT_EVENT=0x04000000u };
typedef struct {
  ApWord version,op,serial,worker,client,uid,status,bytes;
  unsigned char data[AP_TEXT];
} ApService;
_Static_assert(sizeof(ApService)==4016,"ASU1 exchange");
static inline void serve(ApService *s,ApWord status,ApWord bytes) {
  s->version=ASU_VERSION;
  s->op=s->serial?ASU_REPLY:ASU_READY;
  s->status=status;
  s->bytes=bytes;
  asm volatile("int $0x81" ::: "memory","cc");
}
#endif
