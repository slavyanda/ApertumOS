#ifndef APERTUM_EXAMPLE_STATE_SAVE
#define APERTUM_EXAMPLE_STATE_SAVE

// A busy AKV1 writer has not committed. Yield for one write interval
// without consuming keyboard events. Keep the same optimistic revision
// and retry at most once. Leave stale or failed operations to the caller.
static inline ApWord saveState(ApCall *q,const void *data,ApWord bytes,ApWord revision) {
  if (bytes>AP_TEXT) return AP_BAD;
  moveBytes(q->data,data,bytes);
  ApWord result=call(q,AP_STATE_SAVE,bytes,revision,0);
  if (result!=AP_BUSY) return result;
  for (ApWord i=0;i<10;i++)
    if (call(q,AP_YIELD,0,0,0)!=AP_OK) return AP_BUSY;
  moveBytes(q->data,data,bytes);
  return call(q,AP_STATE_SAVE,bytes,revision,0);
}
#endif
