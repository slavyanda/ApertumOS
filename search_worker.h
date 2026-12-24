#ifndef APERTUM_SEARCH_WORKER
#define APERTUM_SEARCH_WORKER
#include "native/search_api.h"
NATIVE_EMBED(search);
_Static_assert(USER_PACKAGE*PAGE_BYTES==APD_INPUT,"APD1 input region");
typedef struct {
  NativeTask task;
  U pid,request;
} SearchWorker;

// All incoming replies are untrusted. The daemon can only return a match
// type and a byte offset inside the immutable bytes of this transaction.
static int searchResponse(const ApdQuery *q,const ApdQuery *sent) {
  if (q->version!=APD_VERSION || q->method!=(sent->method|APD_REPLY) ||
      q->request!=sent->request || q->pid!=sent->pid || q->uid!=sent->uid ||
      q->bytes!=sent->bytes || q->nameBytes!=sent->nameBytes ||
      q->termBytes!=sent->termBytes || q->result>APD_TEXT) return 0;
  if (sent->method==APD_INIT) return !q->result && !q->offset;
  if (q->result==APD_TEXT)
    return sent->termBytes<=sent->bytes && q->offset<=sent->bytes-sent->termBytes;
  return !q->offset && (q->result!=APD_NAME || sent->nameBytes>=sent->termBytes);
}

static int searchTransaction(SearchWorker *w,ApdQuery *request,const B *src) {
  if (!w->task.space || request->bytes>APD_INPUT || (request->bytes && !src)) return 0;
  UserSpace *s=w->task.space;
  request->version=APD_VERSION;
  if (!++w->request) ++w->request;
  request->request=w->request;
  if (request->bytes) memcpy(s->package,src,request->bytes);
  memcpy(s->data,request,sizeof *request);
  int trap=nativeResume(&w->task,10);
  const ApdQuery *reply=(const ApdQuery *)s->data;
  int ok=trap==NATIVE_CALL && searchResponse(reply,request);
  if (ok) {
    request->result=reply->result;
    request->offset=reply->offset;
  }
  memset(s->data,0,PAGE_BYTES);
  if (request->bytes) memset(s->package,0,request->bytes);
  return ok;
}
static void searchStop(SearchWorker *w) {
  nativeDrop(&w->task);
  w->pid=w->request=0;
}
static int searchStart(SearchWorker *w,U pid) {
  if (!pid || w->pid || !nativeStart(&w->task,NATIVE_IMAGE(search))) return 0;
  w->pid=pid;
  ApdQuery init={.method=APD_INIT};
  if (searchTransaction(w,&init,0)) return 1;
  searchStop(w);
  return 0;
}
#endif
