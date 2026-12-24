// ASC1 is a synchronous, kernel-local control endpoint. Services execute on the
// event loop, never in the timer IRQ. Callbacks cannot re-enter the manager.
enum { SVC_LIMIT=8, SVC_HISTORY=32, SVC_RETRIES=5 };
enum { SVC_STATUS, SVC_START, SVC_STOP, SVC_RESTART };
enum { SVC_STOPPED, SVC_WAITING, SVC_RUNNING, SVC_BACKOFF, SVC_FAILED, SVC_UNAVAILABLE };
enum { SVC_OK, SVC_BAD_PACKET, SVC_UNKNOWN, SVC_DENIED };
enum { SVC_OPEN, SVC_POLL, SVC_CLOSE };
enum { SVC_ERROR=-1, SVC_MISSING=-2 };
typedef struct {
  B magic[4], operation, id, reserved[2];
} SvcPacket;
_Static_assert(sizeof(SvcPacket)==8,"ASC1 request");

// No kernel addresses in the response or event history.
typedef struct {
  char name[16];
  U dependencies, state, wanted, streak;
  L since, due, starts, polls, failures;
} SvcInfo;

typedef struct {
  L time;
  U id, state, denied, policy;
} SvcEvent;

typedef struct {
  SvcInfo info;
  U interval;
  // OPEN failure must leave no live resources. POLL returns redraw (0/1),
  // SVC_ERROR for a transient failure or SVC_MISSING if hardware is absent.
  // CLOSE must always release resources and cannot fail.
  int (*call)(int);
} SvcEntry;

typedef struct {
  SvcEntry entries[SVC_LIMIT];
  SvcEvent events[SVC_HISTORY];
  U count, head, used, running;
} SvcManager;

static int svcLookup(const SvcManager *m,const char *name) {
  for (U i=0;i<m->count;i++) {
    const char *s=m->entries[i].info.name;
    U k=0;
    while (s[k] && s[k]==name[k]) k++;
    if (!s[k] && !name[k]) return i;
  }
  return -1;
}

// Only earlier entries may be dependencies, so cycles and self-edges are
// impossible. The same order works for startup and in reverse for teardown.
static int svcRegister(SvcManager *m,U id,const char *name,U dependencies,
                       U interval,int (*call)(int)) {
  if (id!=m->count || id>=SVC_LIMIT || (dependencies>>id) || !call ||
      !name || !*name || svcLookup(m,name)>=0) return 0;
  SvcEntry entry={.interval=interval,.call=call};
  entry.info.dependencies=dependencies;
  entry.info.wanted=1;
  for (U i=0;name[i];i++) {
    if (i>=sizeof entry.info.name-1 || name[i]<'a' || name[i]>'z') return 0;
    entry.info.name[i]=name[i];
  }
  m->entries[m->count++]=entry;
  return 1;
}

static void svcRecord(SvcManager *m,U id,L now,U denied) {
  m->events[m->head]=(SvcEvent){now,id,m->entries[id].info.state,denied,0};
  m->head=(m->head+1)%SVC_HISTORY;
  if (m->used<SVC_HISTORY) m->used++;
}

static void svcTransition(SvcManager *m,U id,U state,L now) {
  SvcInfo *p=&m->entries[id].info;
  if (p->state==state && state!=SVC_BACKOFF) return;
  if (state==SVC_RUNNING) m->running|=1u<<id;
  else m->running&=~(1u<<id);
  p->state=state;
  p->since=now;
  p->due=0;
  svcRecord(m,id,now,0);
}

static void svcRelease(SvcManager *m,U id,L now) {
  U mask=1u<<id;
  for (U j=id+1;j<m->count;j++)
    if (m->entries[j].info.dependencies & mask) mask|=1u<<j;
  for (U j=m->count;j-->id;)
    if (mask & m->running & (1u<<j)) {
      m->entries[j].call(SVC_CLOSE);
      if (j!=id) svcTransition(m,j,SVC_WAITING,now);
    }
}

static void svcFault(SvcManager *m,U id,L now,int reason) {
  SvcInfo *p=&m->entries[id].info;
  if (p->state==SVC_RUNNING) svcRelease(m,id,now);
  if (reason==SVC_MISSING) {
    svcTransition(m,id,SVC_UNAVAILABLE,now);
    return;
  }
  p->failures++;
  if (++p->streak>SVC_RETRIES) {
    svcTransition(m,id,SVC_FAILED,now);
    return;
  }
  svcTransition(m,id,SVC_BACKOFF,now);
  p->due=now+(100u<<(p->streak-1));
}

static int svcAdvance(SvcManager *m,L now,int poll) {
  int repaint=0;
  for (U id=0;id<m->count;id++) {
    SvcEntry *e=&m->entries[id];
    SvcInfo *p=&e->info;
    if (p->state==SVC_RUNNING) {
      if (!poll || !e->interval || now<p->due) continue;
      p->polls++;
      int r=e->call(SVC_POLL);
      if (r<0) {
        svcFault(m,id,now,r);
        repaint=1;
      } else {
        p->due=now+e->interval;
        p->streak=0;
        repaint|=r;
      }
      continue;
    }
    if (!p->wanted || p->state==SVC_FAILED || p->state==SVC_UNAVAILABLE ||
        (p->state==SVC_BACKOFF && now<p->due)) continue;
    if (p->dependencies & ~m->running) {
      svcTransition(m,id,SVC_WAITING,now);
      continue;
    }
    repaint=1;
    int r=e->call(SVC_OPEN);
    if (r<0) svcFault(m,id,now,r);
    else {
      svcTransition(m,id,SVC_RUNNING,now);
      p->starts++;
      p->due=e->interval ? now+e->interval : 0;
    }
  }
  return repaint;
}

// Authorization belongs to the calling session, never to the request.
static int svcDispatch(SvcManager *m,const SvcPacket *q,U size,int admin,L now,SvcInfo *out) {
  if (!q || !out || size!=sizeof *q || q->magic[0]!='A' || q->magic[1]!='S' ||
      q->magic[2]!='C' || q->magic[3]!='1' || q->reserved[0] || q->reserved[1] ||
      q->operation>SVC_RESTART) return SVC_BAD_PACKET;
  U id=q->id, op=q->operation;
  if (id>=m->count) return SVC_UNKNOWN;
  SvcInfo *p=&m->entries[id].info;
  if (op!=SVC_STATUS && !admin) {
    svcRecord(m,id,now,op);
    return SVC_DENIED;
  }
  if (op==SVC_STOP || op==SVC_RESTART) {
    if (p->state==SVC_RUNNING) svcRelease(m,id,now);
    p->wanted=0;
    p->streak=0;
    svcTransition(m,id,SVC_STOPPED,now);
  }
  if ((op==SVC_START || op==SVC_RESTART) && p->state!=SVC_RUNNING) {
    p->wanted=1;
    p->streak=0;
    svcTransition(m,id,SVC_STOPPED,now);
    svcAdvance(m,now,0);
  }
  *out=*p;
  return SVC_OK;
}
