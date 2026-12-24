#ifndef APERTUM_APX_STATE
#define APERTUM_APX_STATE
// AKV1. One value per local UID, pinned publisher and signed application ID.
// The kernel derives all three fields. A caller supplies no path or handle.
// AFS commits the whole value with its generation via the alternate index.
enum { AKV1=0x31564b41u, AKV_PATH=96, AKV_INTERVAL=10 };
typedef struct {
  U magic,bytes,generation,uid,check,reserved;
  B publisher[32];
  char id[24];
} AkvHeader;
_Static_assert(sizeof(AkvHeader)==80 && AP_TEXT+sizeof(AkvHeader)<=4096,"AKV1 record");
static L stateNextWrite[PROFILE_COUNT];

static void stateName(char *out,const B *pin,const char *id) {
  const char *hex="0123456789abcdef";
  copy(out,"@state-");
  for (U j=0;j<32;j++) {
    out[7+j*2]=hex[pin[j]>>4];
    out[8+j*2]=hex[pin[j]&15];
  }
  out[71]='-';
  memcpy(out+72,id,24);
}
static U stateCall(const Package *app,const B *pin,ApCall *q,L now) {
  if ((U)currentUid>=PROFILE_COUNT || app->magic!=APX_MAGIC || app->rights!=(APX_BASIC|AP_RIGHT_STATE) ||
      !app->id[0] || app->id[23] || apxPolicy.mode!=APS_PINNED ||
      __timingsafe_bcmp(pin,apxPolicy.pin,32)) return AP_DENIED;
  U expected=q->arg[0],bytes=q->bytes;
  q->arg[0]=q->bytes=0;
  if (bytes>AP_TEXT || (q->op!=AP_STATE_SAVE &&
      (q->op!=AP_STATE_LOAD || bytes || expected))) return AP_BAD;
  char key[AKV_PATH];
  stateName(key,pin,app->id);
  int i=idByName(APPS,key);
  AkvHeader h={.magic=AKV1,.uid=currentUid};
  if (i>=0) {
    if (nodes[i].type!=APP || nodes[i].size<sizeof h || hidden(i)) return AP_IO;
    memcpy(&h,files[i],sizeof h);
    if (h.magic!=AKV1 || h.uid!=(U)currentUid || !h.generation || h.reserved ||
        h.bytes>AP_TEXT || nodes[i].size!=sizeof h+h.bytes ||
        __timingsafe_bcmp(pin,h.publisher,sizeof h.publisher) ||
        __timingsafe_bcmp(app->id,h.id,sizeof h.id) ||
        h.check!=checksum(files[i]+sizeof h,h.bytes)) return AP_IO;
  } else {
    memcpy(h.id,app->id,sizeof h.id);
    memcpy(h.publisher,pin,sizeof h.publisher);
  }
  q->arg[0]=h.generation;
  if (q->op==AP_STATE_LOAD) {
    if (h.bytes) memcpy(q->data,files[i]+sizeof h,h.bytes);
    q->bytes=h.bytes;
    return AP_OK;
  }
  // Optimistic concurrency. Empty values still advance the revision so
  // stale editors cannot undo a clear. Reject wraparound and disk floods.
  if (expected!=h.generation) return AP_STALE;
  if (expected==~0u) return AP_FULL;
  if (now<stateNextWrite[currentUid]) return AP_BUSY;
  stateNextWrite[currentUid]=now+AKV_INTERVAL;
  // Commits run on the BSP after all process tickets have retired.
  static B record[sizeof h+AP_TEXT];
  h.bytes=bytes;
  h.generation++;
  h.check=checksum(q->data,bytes);
  memcpy(record,&h,sizeof h);
  memcpy(record+sizeof h,q->data,bytes);
  int ok=apsCommit(key,record,sizeof h+bytes);
  memset(record,0,sizeof h+bytes);
  if (!ok) return ioError?AP_IO:AP_FULL;
  q->arg[0]=h.generation;
  return AP_OK;
}
#endif
