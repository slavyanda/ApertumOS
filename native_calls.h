// Kernel end of APC1. The application cannot choose its identity, rights,
// inode or destination window. User memory is quiescent during dispatch.
#include "native/api.h"
#include "native_surface.h"
#include "native/channel.h"
#include "native/document.h"
#include "native/unit.h"
typedef struct {
  B *draft,*original;
  L nextWrite;
  ApMarks marks;
  U revision,bytes,parent,writable,painted,dirty;
  char name[256];
} NativeDocument;
typedef struct { U bytes,sequence; B data[APM_MAX]; } NativePacket;
typedef struct { int slot; U token,pid,sent,head,count; NativePacket queue[APM_DEPTH]; } NativeChannel;
enum { NATIVE_EVENTS=64, NATIVE_APX=NATIVE_KINDS, NATIVE_APX_IPC, NATIVE_APX_STATE, NATIVE_APX_GRAPHICS,
       NATIVE_APX_CHANNEL,NATIVE_APX_READER,NATIVE_APX_WRITER,NATIVE_APX_CLIENT };
typedef struct SearchJob SearchJob;
typedef struct {
  SearchJob *search;
  NativeSurface surface;
  B publisher[32];
  U kind, uid, caps, handle, serial, nextHandle;
  int inode, pending, missing;
  U queue[NATIVE_EVENTS], head, count;
  UserSpace *space;
  B *snapshot;
  U snapshotPages,reportBytes;
  NativeChannel channel;
  NativeDocument document;
  U signal;
  ApView view;
} NativePort;
static NativePort nativePorts[APP_END-A1_END];
_Static_assert(CAP==AP_FILE_LIMIT && APP_END-BUILTIN<=AP_PROCESSES,"APC1 bounds");

static U nativeRights(U kind) {
  U common=AP_RIGHT_OUTPUT|AP_RIGHT_KEYS|AP_RIGHT_INFO;
  if (kind==NATIVE_APX_CLIENT) return common|AP_RIGHT_CLIENT;
  if (kind==NATIVE_EDITOR || kind==NATIVE_APX_READER || kind==NATIVE_APX_WRITER)
    return common|AP_RIGHT_DOCUMENT;
  if (kind==NATIVE_TALK || kind==NATIVE_APX_CHANNEL) return common|AP_RIGHT_CHANNEL;
  if (kind==NATIVE_GRAPH || kind==NATIVE_APX_GRAPHICS) return common|AP_RIGHT_GRAPHICS;
  if (kind==NATIVE_FINDER) return common|AP_RIGHT_FIND;
  if (kind==NATIVE_APX) return common;
  if (kind==NATIVE_APX_STATE) return common|AP_RIGHT_STATE;
  if (kind==NATIVE_APX_IPC) return common|AP_RIGHT_IPC;
  if (kind==NATIVE_MONITOR) return common|AP_RIGHT_TOP|AP_RIGHT_IPC;
  if (kind==NATIVE_VIEWER || kind==NATIVE_REPORT) return common|AP_RIGHT_READ;
  if (kind==NATIVE_JOURNAL) return common|AP_RIGHT_READ|AP_RIGHT_APPEND;
  return 0;
}
#include "native_channel.h"
static U nativePermission(U op) {
  switch (op) {
    case AP_UNIT_INFO: case AP_UNIT_ASK: case AP_UNIT_TAKE: case AP_UNIT_CLOSE: return AP_RIGHT_CLIENT;
    case AP_DOC_LOAD: case AP_DOC_SAVE: case AP_DOC_PAINT: return AP_RIGHT_DOCUMENT;
    case AP_CHANNEL_INFO: case AP_CHANNEL_READ: case AP_CHANNEL_SEND: case AP_CHANNEL_CLOSE: return AP_RIGHT_CHANNEL;
    case AP_SURFACE_CREATE: case AP_BLIT: case AP_SURFACE_DROP: return AP_RIGHT_GRAPHICS;
    case AP_STATE_LOAD: case AP_STATE_SAVE: return AP_RIGHT_STATE;
    case AP_FIND: case AP_RESULTS: case AP_OPEN_RESULT: return AP_RIGHT_FIND;
    case AP_PRESENT: return AP_RIGHT_OUTPUT;
    case AP_WAIT: return AP_RIGHT_KEYS;
    case AP_HEAP_INFO: case AP_HEAP_ALLOC: case AP_HEAP_FREE: case AP_HEAP_SEAL: case AP_HEAP_RESET:
    case AP_DESCRIBE: case AP_YIELD: return AP_RIGHT_INFO;
    case AP_OPEN: case AP_READ: case AP_CLOSE: return AP_RIGHT_READ;
    case AP_APPEND: return AP_RIGHT_APPEND;
    case AP_TOP: return AP_RIGHT_TOP;
    case AP_SEND: case AP_RECEIVE: return AP_RIGHT_IPC;
    default: return 0;
  }
}
static int nativeLine(const ApRow *row) {
  if (row->color>AP_COLOR_ALERT) return 0;
  U n=0;
  while (n<AP_LINE && row->text[n]) ++n;
  return n<AP_LINE && nativeText((const B *)row->text,n,0);
}
static U nativePresent(NativePort *p,const ApView *view) {
  if (p->surface.pixels && view->lines) return AP_BAD;
  if (view->lines>CAP || view->first>(view->lines>AP_VISIBLE?view->lines-AP_VISIBLE:0))
    return AP_BAD;
  for (U j=0;j<AP_ROWS;j++) if (!nativeLine(&view->row[j])) return AP_BAD;
  memcpy(&p->view,view,sizeof p->view);
  return AP_OK;
}
#include "native_document.h"
static void nativeQueue(NativePort *p,U key) {
  if ((key&(APT_POINT|APT_DRAG))==(APT_POINT|APT_DRAG) && p->count) {
    U tail=(p->head+p->count-1)%NATIVE_EVENTS;
    if ((p->queue[tail]&(APT_POINT|APT_DRAG))==(APT_POINT|APT_DRAG)) {
      p->queue[tail]=key;
      return;
    }
  }
  if (key&AP_SCROLL && p->count) {
    U tail=(p->head+p->count-1)%NATIVE_EVENTS;
    if (p->queue[tail]&AP_SCROLL) { p->queue[tail]=key; return; }
  }
  if (p->count<NATIVE_EVENTS) p->queue[(p->head+p->count++)%NATIVE_EVENTS]=key;
}
static U nativeDequeue(NativePort *p) {
  if (p->signal && !p->count) { p->signal=0; return p->caps&AP_RIGHT_CLIENT?AP_UNIT_EVENT:AP_CHANNEL_EVENT; }
  if (!p->count) return 0;
  U key=p->queue[p->head];
  p->head=(p->head+1)%NATIVE_EVENTS;
  p->count--;
  return key;
}

static int nativeFileLive(const NativePort *p) {
  if (p->kind==NATIVE_REPORT)
    return p->snapshot && p->reportBytes<p->snapshotPages*PAGE_BYTES;
  int i=p->inode;
  if (p->missing)
    return p->kind==NATIVE_JOURNAL && idByName(ROOT,"journal.txt")<0;
  return (U)i<INBOX && nodes[i].type==TXT && nodeSerial[i]==p->serial &&
         !hidden(i) && (p->kind!=NATIVE_JOURNAL || (i>0 && nodes[i].parent==ROOT &&
         eq(nodes[i].name,"journal.txt")));
}
// Replace the read-only snapshot while its owner is suspended. The next
// entry reloads CR3. Unpublish all old PTEs before returning their pages.
static int nativeSnapshotSize(NativePort *p,U bytes) {
  if (!p->space || bytes>CAP) return 0;
  U pages=(bytes+PAGE_BYTES-1)/PAGE_BYTES;
  if (pages==p->snapshotPages) {
    if (pages) memset(p->snapshot,0,pages*PAGE_BYTES);
    return 1;
  }
  B *fresh=pages?newPages(pages,1,PAGE_LIMIT):0;
  if (pages && !fresh) return 0;
  if (p->snapshot) {
    for (U j=0;j<p->snapshotPages;j++) p->space->pt[AP_FILE_PAGE+j]=0;
    memset(p->snapshot,0,p->snapshotPages*PAGE_BYTES);
    dropPages(p->snapshot);
  }
  p->snapshot=fresh;
  p->snapshotPages=pages;
  if (pages) userMap(p->space,AP_FILE_PAGE,fresh,pages,nxBit);
  return 1;
}
static U nativeFileOpen(NativePort *p,ApCall *q) {
  if (p->handle || !p->space) return AP_BAD;
  if (!nativeFileLive(p)) return AP_MISSING;
  if (!++p->nextHandle) ++p->nextHandle;
  q->arg[0]=p->handle=p->nextHandle;
  return AP_OK;
}
static U nativeRead(NativePort *p,ApCall *q) {
  if (!nativeFileLive(p)) return AP_STALE;
  if (p->kind==NATIVE_REPORT) {
    q->arg[0]=p->reportBytes;
    return AP_OK;
  }
  U n=p->missing ? 0 : (U)length(files[p->inode]);
  if (n>=CAP) return AP_BAD;
  if (!nativeSnapshotSize(p,n+1)) return AP_FULL;
  // AFS also allows tabs and CR. Convert unsupported controls to spaces;
  // the user renderer receives only complete, printable UTF-8 glyphs.
  if (n) {
    memcpy(p->snapshot,files[p->inode],n);
    for (U j=0;j<n;j++)
      if (p->snapshot[j]<32 && p->snapshot[j]!='\n') p->snapshot[j]=' ';
    if (!nativeText(p->snapshot,n,1)) {
      nativeSnapshotSize(p,0);
      return AP_BAD;
    }
  }
  q->arg[0]=n;
  return AP_OK;
}
static U nativeAppend(NativePort *p,const B *data,U n) {
  if (!n || n>110 || !nativeText(data,n,0)) return AP_BAD;
  if (!nativeFileLive(p)) return AP_STALE;
  if (!syncVolume()) return AP_IO;
  int fresh=p->missing;
  int i=fresh?create(ROOT,"journal.txt",TXT):p->inode;
  if (i<0) return AP_FULL;
  U old=length(files[i]);
  U sep=old && files[i][old-1]!='\n';
  if (old+sep+n+1>=CAP) return AP_FULL;
  Node saved=nodes[i];
  if (sep) files[i][old]='\n';
  memcpy(files[i]+old+sep,data,n);
  files[i][old+sep+n]='\n';
  files[i][old+sep+n+1]=0;
  changed[i]=1;
  if (!syncVolume()) {
    if (fresh) erase(i);
    else {
      memset(files[i]+old,0,sep+n+2);
      nodes[i]=saved;
      changed[i]=0;
#ifdef APERTUM_AFS4
      if (afs4) a4Now[i]=a4Last[i];
#endif
    }
    return AP_IO;
  }
  if (fresh) {
    p->inode=i;
    p->serial=nodeSerial[i];
    p->missing=0;
    listDir();
  }
  return AP_OK;
}
static void nativeUsage(ApSnapshot *list);
static void nativeSnapshot(ApSnapshot *list) {
  memset(list,0,sizeof *list);
  list->free=frameFree;
  list->total=frameTotal;
  list->ticks=(U)runtimeClock;
  for (int a=BUILTIN;a<APP_END;++a) if (win[a].active) {
    ApProcess *d=&list->tasks[list->count++];
    const Process *p=&proc[a];
    d->pid=p->pid;
    d->state=p->halted?3:p->paused?2:p->wake>runtimeClock?1:0;
    d->steps=p->steps;
    d->native=a>=A1_END;
    U n=length(title[a]);
    if (n>=sizeof d->name) n=sizeof d->name-1;
    while (n && ((B)title[a][n]&192)==128) --n;
    memcpy(d->name,title[a],n);
  }
  nativeUsage(list);
}

// The process ID comes from the live slot. File operations check both the
// session and descriptor on every call, including after a rename or purge.
static U nativeHeap(NativePort *,ApCall *);
static U unitClientCall(NativePort *,Process *,ApCall *);
static U nativeState(NativePort *,Process *,ApCall *);
static U searchRequest(NativePort *,Process *,ApCall *);
static U nativeDispatch(NativePort *p,Process *process,ApCall *q) {
  if (currentUid<0 || (U)currentUid!=p->uid || p->caps!=nativeRights(p->kind))
    return AP_DENIED;
  if (q->version!=AP_VERSION || q->bytes>AP_TEXT || q->result ||
      (q->op!=AP_SEND && q->op!=AP_DOC_SAVE && q->arg[1]) || q->arg[2] || q->arg[3]) return AP_BAD;
  U right=nativePermission(q->op);
  if (!right) return AP_BAD;
  if (!(p->caps&right)) return AP_DENIED;
  if (q->op>=AP_HEAP_INFO && q->op<=AP_HEAP_RESET) return nativeHeap(p,q);
  if (right==AP_RIGHT_CLIENT) return unitClientCall(p,process,q);
  if (right==AP_RIGHT_DOCUMENT) return documentCall(p,q);
  if (right==AP_RIGHT_CHANNEL) return channelCall(p,process,q);
  if (right==AP_RIGHT_GRAPHICS) {
    if (q->op==AP_SURFACE_CREATE && p->view.lines) return AP_BAD;
    return nativeSurfaceCall(&p->surface,p->space,q);
  }
  if (right==AP_RIGHT_STATE) return nativeState(p,process,q);
  if (right==AP_RIGHT_FIND) return searchRequest(p,process,q);
  U a=q->arg[0],b=q->arg[1],n=q->bytes;
  if (q->op!=AP_APPEND && q->op!=AP_PRESENT && n) return AP_BAD;
  if (q->op==AP_READ || q->op==AP_APPEND || q->op==AP_CLOSE) {
    if (!a || a!=p->handle || !p->space) return AP_STALE;
  } else if (q->op!=AP_WAIT && q->op!=AP_SEND && a) return AP_BAD;
  q->bytes=0;
  q->arg[0]=q->arg[1]=0;
  switch (q->op) {
    case AP_PRESENT: return n==sizeof(ApView)?nativePresent(p,(const ApView *)q->data):AP_BAD;
    case AP_WAIT:
      if (a>6000) return AP_BAD;
      if (p->count || p->signal) q->arg[0]=nativeDequeue(p);
      else {
        p->pending=1;
        process->wake=runtimeClock+(a?a:0x7fffffffu);
      }
      return AP_OK;
    case AP_DESCRIBE: {
      ApIdentity *r=(ApIdentity *)q->data;
      *r=(ApIdentity){.pid=process->pid,.uid=p->uid,.caps=p->caps,.ticks=runtimeClock};
      copy(r->login,profiled()?fs.profiles.user[currentUid].name:"local");
      q->bytes=sizeof *r;
      return AP_OK;
    }
    case AP_OPEN: return nativeFileOpen(p,q);
    case AP_READ: return nativeRead(p,q);
    case AP_APPEND: return nativeAppend(p,q->data,n);
    case AP_CLOSE:
      p->handle=0;
      nativeSnapshotSize(p,0);
      return AP_OK;
    case AP_TOP:
      nativeSnapshot((ApSnapshot *)q->data);
      q->bytes=sizeof(ApSnapshot);
      return AP_OK;
    case AP_SEND:
      q->arg[0]=messageSend(process,a,b);
      return AP_OK;
    case AP_RECEIVE: {
      A1Message m=messageReceive(process);
      q->arg[0]=m.sender;
      q->arg[1]=m.word;
      return AP_OK;
    }
    case AP_YIELD: return AP_OK;
  }
  return AP_BAD;
}
