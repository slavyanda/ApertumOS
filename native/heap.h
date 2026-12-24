#ifndef APERTUM_HEAP
#define APERTUM_HEAP
// Include app.h before this header. Handles are local to the current
// process. A successful reserve commits capacity, but maps no data pages.
#include "heap_api.h"
static inline void *heapPointer(ApMemory m) {
  if (!m.token || !m.pages || m.pages>AHM_MAX_PAGES || m.page<AHM_FIRST ||
      m.page>AHM_STOP-m.pages) return (void *)0;
  return (void *)(0xffff800000000000ULL+(unsigned long long)m.page*AHM_PAGE_SIZE);
}
static inline ApWord heapReserve(ApCall *q,ApMemory *m,ApWord pages) {
  if (!m || m->token) return AP_BAD;
  ApWord status=call(q,AP_HEAP_ALLOC,0,pages,0);
  if (status!=AP_OK) return status;
  if (q->bytes!=sizeof *m) return AP_BAD;
  ApMemory result;
  moveBytes(&result,q->data,sizeof result);
  if (result.pages!=pages || !heapPointer(result)) return AP_BAD;
  *m=result;
  return AP_OK;
}
static inline ApWord heapFree(ApCall *q,ApMemory *m) {
  if (!m || !m->token) return AP_BAD;
  ApWord status=call(q,AP_HEAP_FREE,0,m->token,0);
  if (status==AP_OK) *m=(ApMemory){0};
  return status;
}
static inline ApWord heapSeal(ApCall *q,ApMemory m) {
  return call(q,AP_HEAP_SEAL,0,m.token,0);
}
static inline ApWord heapReset(ApCall *q,ApMemory m) {
  return call(q,AP_HEAP_RESET,0,m.token,0);
}
static inline ApWord heapInfo(ApCall *q,ApHeapInfo *info) {
  ApWord status=call(q,AP_HEAP_INFO,0,0,0);
  if (status!=AP_OK) return status;
  if (q->bytes!=sizeof *info) return AP_BAD;
  moveBytes(info,q->data,sizeof *info);
  return info->version==AHM_VERSION?AP_OK:AP_BAD;
}
#endif
