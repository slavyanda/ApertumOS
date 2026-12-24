#ifndef APERTUM_SEARCH_SERVICE
#define APERTUM_SEARCH_SERVICE
#include "search_worker.h"

typedef struct { U id,serial,match,offset,stamp; } SearchHit;
struct SearchJob {
  U owner,pid,termBytes,state,next,at,total,epoch,count;
  B term[APD_TERM];
  SearchHit hits[INBOX];
};
static SearchWorker searchWorker;
static U searchEpoch=1,searchRequests,searchFailures,searchCursor;
static U searchNextPid=0x10000000;
static int searchReady(void) {
  return svcManager.entries[SVC_SEARCH].info.state==SVC_RUNNING && searchWorker.pid;
}
static void searchDispose(NativePort *p) {
  if (!p->search) return;
  memset(p->search,0,sizeof *p->search);
  windowFree(p->search);
  p->search=0;
}

// A token only refers to the current process's own result vector. Inode
// reuse, moves into the trash, service restarts and user changes invalidate
// access. The daemon never supplies a path, handle, UID or file selector.
static int searchVisible(U i) {
  return i<INBOX && nodes[i].type==TXT && !hidden(i);
}
static int searchFresh(const SearchHit *h) {
  return searchVisible(h->id) && nodeSerial[h->id]==h->serial;
}
static U searchRequest(NativePort *p,Process *process,ApCall *q) {
  if (p->kind!=NATIVE_FINDER || !searchReady()) return AP_DENIED;
  SearchJob *job=p->search;
  U arg=q->arg[0],n=q->bytes;
  q->arg[0]=q->bytes=0;
  if (q->op==AP_FIND) {
    if (arg || !n || n>APD_TERM || !nativeText(q->data,n,0)) return AP_BAD;
    if (!job) {
      job=windowAlloc(sizeof *job);
      if (!job) return AP_FULL;
      p->search=job;
    }
    memset(job,0,sizeof *job);
    job->owner=p->uid;
    job->pid=process->pid;
    job->epoch=searchEpoch;
    job->state=APD_PENDING;
    // Freeze the set of eligible nodes, not their data. Compact the
    // results in place: the write cursor never passes the read cursor.
    for (U i=0;i<INBOX;i++) if (searchVisible(i))
      job->hits[job->total++]=(SearchHit){.id=i,.serial=nodeSerial[i]};
    if (!job->total) job->state=APD_DONE;
    job->termBytes=n;
    memcpy(job->term,q->data,n);
    return AP_OK;
  }
  if (n) return AP_BAD;
  if (!job || job->epoch!=searchEpoch || job->owner!=p->uid || job->pid!=process->pid)
    return AP_STALE;
  if (q->op==AP_RESULTS) {
    ApSearchPage *page=(ApSearchPage *)q->data;
    memset(page,0,sizeof *page);
    page->state=job->state;
    page->count=job->count;
    page->scanned=job->next;
    page->total=job->total;
    U end=job->count>AP_VISIBLE?job->count-AP_VISIBLE:0;
    page->first=arg<end?arg:end;
    for (U i=0;i<AP_VISIBLE && page->first+i<job->count;i++) {
      SearchHit *hit=job->hits+page->first+i;
      if (!searchFresh(hit)) return AP_STALE;
      ApMatch *row=page->row+i;
      row->match=hit->match;
      char *name=nodes[hit->id].name;
      U bytes=length(name);
      if (bytes>=sizeof row->name) {
        bytes=sizeof row->name-1;
        while (bytes && ((B)name[bytes]&192)==128) --bytes;
      }
      if (!nativeText((const B *)name,bytes,0)) copy(row->name,"?");
      else memcpy(row->name,name,bytes);
    }
    q->bytes=sizeof *page;
    return AP_OK;
  }
  if (q->op!=AP_OPEN_RESULT || arg>=job->count) return AP_BAD;
  SearchHit *hit=job->hits+arg;
  if (!searchFresh(hit)) return AP_STALE;
  // Recheck the offset against the current text. An edit never lets a
  // stale byte index escape the file or place the caret in a UTF-8 pair.
  U nbytes=length(files[hit->id]);
  U at=hit->match==APD_TEXT?hit->offset:0;
  if (hit->match==APD_TEXT) {
    if (at>nbytes || job->termBytes>nbytes-at ||
        hit->stamp!=checksum(files[hit->id]+at,job->termBytes)) return AP_STALE;
  } else if (hit->stamp!=checksum(nodes[hit->id].name,length(nodes[hit->id].name)))
    return AP_STALE;
  while (at && ((B)files[hit->id][at]&192)==128) --at;
  openText(hit->id);
  if (file!=(int)hit->id) return AP_FULL;
  pos=at;
  return AP_OK;
}

// One 32 KiB read-only window at a time. Repeat the last termBytes-1
// bytes at each boundary, so matches are not lost on a page split.
static int searchSlice(SearchJob *job) {
  while (job->next<job->total && !searchFresh(job->hits+job->next)) {
    job->at=0;
    ++job->next;
  }
  if (job->next>=job->total) { job->state=APD_DONE; return 0; }
  SearchHit *source=job->hits+job->next;
  U id=source->id;
  U lengthNow=length(files[id]);
  if (job->at>lengthNow) job->at=0;
  U bytes=lengthNow-job->at;
  if (bytes>APD_INPUT) bytes=APD_INPUT;
  ApdQuery q={.method=APD_SCAN,.uid=job->owner,.pid=job->pid,
              .nameBytes=length(nodes[id].name),.termBytes=job->termBytes,.bytes=bytes};
  memcpy(q.term,job->term,q.termBytes);
  memcpy(q.name,nodes[id].name,q.nameBytes);
  ++searchRequests;
  if (!searchTransaction(&searchWorker,&q,(const B *)files[id]+job->at)) return -1;
  if (q.result) {
    U offset=job->at+q.offset;
    U stamp=q.result==APD_TEXT?checksum(files[id]+offset,job->termBytes)
                           :checksum(nodes[id].name,q.nameBytes);
    job->hits[job->count++]=(SearchHit){id,nodeSerial[id],q.result,offset,stamp};
  } else if (job->at+bytes<lengthNow) {
    job->at+=bytes-(job->termBytes-1);
    return 0;
  }
  if (++job->next>=job->total) job->state=APD_DONE;
  job->at=0;
  return 0;
}

static int svcSearch(int phase) {
  if (phase==SVC_CLOSE) {
    ++searchEpoch;
    searchStop(&searchWorker);
    return 0;
  }
  if (!userReady()) return SVC_MISSING;
  if (!searchWorker.pid) {
    U id=searchNextPid++;
    if (searchNextPid>=0x20000000) searchNextPid=0x10000000;
    if (!searchStart(&searchWorker,id)) { ++searchFailures; return SVC_ERROR; }
  }
  if (phase!=SVC_POLL || lock || currentUid<0) return 0;
  for (U step=0;step<NATIVE_SLOTS;step++) {
    U slot=searchCursor++%NATIVE_SLOTS;
    NativePort *p=nativePorts+slot;
    SearchJob *job=p->search;
    Process *client=proc+A1_END+slot;
    if (!job || job->state!=APD_PENDING || job->epoch!=searchEpoch ||
        job->owner!=(U)currentUid || p->uid!=(U)currentUid || job->pid!=client->pid ||
        client->paused || client->halted) continue;
    if (searchSlice(job)<0) { ++searchFailures; return SVC_ERROR; }
    if (job->state==APD_DONE && p->pending) client->wake=0;
    break;
  }
  return 0;
}
#endif
