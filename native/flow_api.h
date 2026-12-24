#ifndef APERTUM_FLOW_API
#define APERTUM_FLOW_API
#include "api.h"
// APF1 passes a sealed job descriptor and immutable input to one process
// per filter. Only the result and the optional merge workspace are writable.
enum { APF_VERSION=0x31465041, APF_LIMIT=AP_FILE_LIMIT, APF_STAGES=8, APF_PATTERN=96,
       APF_INPUT=96, APF_OUTPUT=144, APF_TEMP=192 };
enum { APF_COPY=1, APF_MATCH, APF_REJECT, APF_SORT, APF_UNIQ, APF_HEAD, APF_TAIL,
       APF_COUNT, APF_UPPER, APF_LOWER, APF_LINES, APF_REVERSE };
enum { APF_OK, APF_BAD, APF_FULL, APF_FAULT, APF_TIMEOUT, APF_OOM };
typedef struct {
  ApWord op,value,bytes;
  unsigned char pattern[APF_PATTERN];
} ApFilter;
typedef struct {
  ApWord version,job,pid,uid,stage,bytes,words;
  ApFilter filter;
} ApFlow;
typedef struct {
  ApWord version,job,pid,stage,status,bytes;
} ApFlowReply;
_Static_assert(sizeof(ApFlow)==136 && sizeof(ApFlowReply)==24,"APF1 descriptors");
static inline int flowValid(const ApFlow *f,const ApFlowReply *r) {
  return f->version==APF_VERSION && r->version==APF_VERSION && f->job==r->job &&
         f->pid==r->pid && r->stage==f->stage && r->status<=APF_FULL &&
         (r->status?!r->bytes:r->bytes<APF_LIMIT);
}
#endif
