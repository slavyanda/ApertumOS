#ifndef APERTUM_FLOW_SERVICE
#define APERTUM_FLOW_SERVICE
#include "flow_plan.h"
NATIVE_EMBED(flow);
enum { FLOW_LIMIT=8, FLOW_PER_UID=2, FLOW_PAGES=CAP/PAGE_BYTES, FLOW_BUDGET=1200 };
_Static_assert(FLOW_LIMIT<=NATIVE_BATCH && CAP==APF_LIMIT && APF_INPUT+FLOW_PAGES<APF_OUTPUT &&
               APF_OUTPUT+FLOW_PAGES<APF_TEMP && APF_TEMP+2*CAP*sizeof(U)/PAGE_BYTES<512,
               "APF1 virtual ranges");
typedef struct {
  FlowPlan plan;
  ApFlow request;
  U id,uid,stage,paused,ready,status,bytes,tempPages,quanta,announced;
  U dir,serial;
  B *input,*output;
  U *temp;
} FlowJob;
// Only sealed, owner-scoped snapshots survive a switch. Threads may compute
// on other CPUs or while locked. Opening a path, publishing a result and
// receiving a command always require the owner's foreground session.
static FlowJob flowJobs[FLOW_LIMIT];
static NativeTask flowTasks[FLOW_LIMIT];
static U flowId,flowPid=0x20000000u,flowCursor;
static int flowEnabled(void);
static void flowFree(void *p,U pages) {
  if (p) {
    memset(p,0,pages*PAGE_BYTES);
    dropPages(p);
  }
}
static void flowRelease(FlowJob *job) {
  nativeDrop(flowTasks+(job-flowJobs));
  flowFree(job->temp,job->tempPages);
  flowFree(job->output,FLOW_PAGES);
  job->temp=0;
  job->tempPages=0;
  job->output=0;
}
static void flowDrop(FlowJob *job) {
  flowRelease(job);
  flowFree(job->input,FLOW_PAGES);
  memset(job,0,sizeof *job);
}
static void flowDropUser(int uid) {
  for (int i=0;i<FLOW_LIMIT;i++)
    if (flowJobs[i].id && flowJobs[i].uid==(U)uid) flowDrop(flowJobs+i);
}
static int flowOwn(const FlowJob *job) {
  return job->id && currentUid>=0 && job->uid==(U)currentUid && !lock;
}
static int flowText(const B *text,U n) {
  if (n>=CAP) return 0;
  U start=0;
  for (U i=0;i<=n;i++) if (i==n || text[i]=='\r' || text[i]=='\t') {
    if (!nativeText(text+start,i-start,1)) return 0;
    start=i+1;
  }
  return 1;
}

// A stage has one private CPU context. No window slot, directory handle,
// channel or user-selected pointer is involved. Both guard gaps are unmapped.
static int flowPrepare(FlowJob *job) {
  NativeTask *t=flowTasks+(job-flowJobs);
  U n=job->bytes;
  if (!job->input || job->stage>=job->plan.count || n>=CAP || flowPid>=0x30000000u ||
      !nativeStart(t,NATIVE_IMAGE(flow))) return 0;
  ApFlow *f=&job->request;
  *f=(ApFlow){.version=APF_VERSION,.job=job->id,.pid=flowPid++,.uid=job->uid,
              .stage=job->stage,.bytes=n,.filter=job->plan.stage[job->stage]};
  job->output=newPages(FLOW_PAGES,1,PAGE_LIMIT);
  if (!job->output) return 0;
  if (f->filter.op==APF_SORT || f->filter.op==APF_REVERSE) {
    U count=n && job->input[n-1]!='\n';
    for (U i=0;i<n;++i) count+=job->input[i]=='\n';
    f->words=2*count;
    if (count) {
      job->tempPages=(f->words*sizeof(U)+PAGE_BYTES-1)/PAGE_BYTES;
      job->temp=newPages(job->tempPages,1,PAGE_LIMIT);
      if (!job->temp) return 0;
      userMap(t->space,APF_TEMP,(B *)job->temp,job->tempPages,nxBit|PTE_WRITE);
    }
  }
  memcpy(t->space->package,f,sizeof *f);
  userMap(t->space,APF_INPUT,job->input,FLOW_PAGES,nxBit);
  userMap(t->space,APF_OUTPUT,job->output,FLOW_PAGES,nxBit|PTE_WRITE);
  t->regs.cx=userVA(APF_INPUT);
  t->regs.r8=userVA(APF_OUTPUT);
  t->regs.r9=job->temp?userVA(APF_TEMP):0;
  job->quanta=0;
  return 1;
}
static void flowError(FlowJob *job,U status) {
  flowRelease(job);
  flowFree(job->input,FLOW_PAGES);
  job->input=0;
  job->bytes=0;
  job->ready=1;
  job->status=status;
}
static void flowFinish(FlowJob *job,int trap) {
  NativeTask *t=flowTasks+(job-flowJobs);
  if (trap==NATIVE_QUANTUM) {
    if (++job->quanta>=FLOW_BUDGET) flowError(job,APF_TIMEOUT);
    return;
  }
  if (trap) { flowError(job,APF_FAULT);return; }
  ApFlowReply r;
  memcpy(&r,t->space->data,sizeof r);
  if (!flowValid(&job->request,&r) || !flowText(job->output,r.bytes)) {
    flowError(job,APF_FAULT);
    return;
  }
  if (r.status) { flowError(job,r.status);return; }
  // Transfer ownership only after the previous CR3 has been retired. The
  // next process cannot see any bytes beyond the published reply length.
  B *result=job->output;
  job->output=0;
  flowRelease(job);
  memset(result+r.bytes,0,CAP-r.bytes);
  flowFree(job->input,FLOW_PAGES);
  job->input=result;
  job->bytes=r.bytes;
  job->ready=++job->stage==job->plan.count;
}
static int flowTarget(FlowJob *job,char *path) {
  if (!flowOwn(job) || !*path || length(path)>255) return 0;
  char copyPath[256],*name;
  copy(copyPath,path);
  int d=destination(copyPath,&name);
  if (!directory(d) || d==INBOX || d==APPS || hidden(d) || !legal(name) ||
      idByName(d,name)>=0) return 0;
  job->dir=d;
  job->serial=nodeSerial[d];
  copy(job->plan.target,name);
  return 1;
}
static int flowSave(FlowJob *job) {
  if (!flowOwn(job) || !job->ready || job->status || !job->input || !job->plan.target[0] ||
      !mounted || ioError || streamActive() || job->dir>ROOT ||
      job->dir==APPS || job->dir==INBOX || nodeSerial[job->dir]!=job->serial ||
      !directory(job->dir) || hidden(job->dir) || idByName(job->dir,job->plan.target)>=0 ||
      !profileSpace() || !syncVolume()) return 0;
  int i=create(job->dir,job->plan.target,TXT);
  if (i<=0) return 0;
  memcpy(files[i],job->input,job->bytes+1);
  if (!syncVolume()) { erase(i);return 0; }
  listDir();
  return 1;
}
static char *flowState(FlowJob *j) {
  if (j->paused) return "paused";
  if (!j->ready) return "running";
  switch (j->status) {
    case APF_OK:return "ready";
    case APF_FULL:return "result too large";
    case APF_BAD:return "invalid input";
    case APF_TIMEOUT:return "CPU budget exceeded";
    case APF_OOM:return "out of memory";
    default:return "isolated worker fault";
  }
}
static void flowMessage(FlowJob *job,char *state) {
  char row[64];
  copy(row,"Job ");
  copy(row+length(row),decimal64(job->id));
  copy(row+length(row),"  ");
  copy(row+length(row),state);
  logline(row);
}
static int flowPoll(void) {
  U ready=0,issued=0;
  int repaint=0;
  // At most one tranche of work per tick, including the BSP. Rotate the
  // first slot so that an earlier owner cannot monopolize a single CPU.
  for (U scanned=0;scanned<FLOW_LIMIT && issued<=userApCount;scanned++) {
    U i=flowCursor;
    flowCursor=(flowCursor+1)%FLOW_LIMIT;
    FlowJob *job=flowJobs+i;
    if (!job->id || job->paused || job->ready) continue;
    if (!flowTasks[i].space && !flowPrepare(job)) { flowError(job,APF_OOM);continue; }
    ready|=1u<<i;
    ++issued;
  }
  if (ready) {
    int traps[NATIVE_BATCH];
    nativeRunGroup(flowTasks,ready,traps,1);
    for (U i=0;i<FLOW_LIMIT;i++) if (ready&(1u<<i)) flowFinish(flowJobs+i,traps[i]);
  }
  for (U i=0;i<FLOW_LIMIT;i++) {
    FlowJob *job=flowJobs+i;
    if (!job->ready || job->announced || !flowOwn(job) || streamActive()) continue;
    job->announced=1;
    repaint=1;
    if (!job->status && job->plan.target[0]) {
      if (flowSave(job)) {
        flowMessage(job,"saved");
        flowDrop(job);
      } else {
        job->plan.target[0]=0;
        flowMessage(job,"not saved / result retained");
      }
    } else flowMessage(job,flowState(job));
  }
  return repaint;
}
static void flowSubmit(char *text,int echo) {
  if (!flowEnabled() || currentUid<0 || lock) { logline("Application service unavailable");return; }
  FlowJob *job=0;
  U count=0;
  for (U i=0;i<FLOW_LIMIT;i++) {
    if (flowOwn(flowJobs+i)) ++count;
    if (!job && !flowJobs[i].id) job=flowJobs+i;
  }
  if (!job || count>=FLOW_PER_UID || flowId>=99999999) {
    logline("Job limit. Use jobs or job ID drop");
    return;
  }
  if (!flowParse(&job->plan,text,echo)) { logline("Invalid pipeline / type flow");return; }
  const B *src=(B *)job->plan.source;
  if (!echo) {
    int i=resolve(job->plan.source);
    if ((U)i>=INBOX || hidden(i) || nodes[i].type!=TXT) {
      logline("Select a visible text file");
      return;
    }
    src=(B *)files[i];
  }
  U n=length((char *)src);
  if (!flowText(src,n) || (echo && n+1>=CAP)) { logline("Invalid text");return; }
  job->id=flowId+1;
  job->uid=currentUid;
  if (*job->plan.target && !flowTarget(job,job->plan.target)) {
    flowDrop(job);
    logline("Choose a new file in a writable folder");
    return;
  }
  job->input=newPages(FLOW_PAGES,1,PAGE_LIMIT);
  if (!job->input) { flowDrop(job);logline("Out of memory");return; }
  memcpy(job->input,src,n);
  if (echo) job->input[n++]='\n';
  job->bytes=n;
  ++flowId;
  flowMessage(job,"queued");
}
static void flowShow(FlowJob *job) {
  U i=0;
  for (int row=0;i<job->bytes && row<24;row++) {
    char text[64];
    U n=0;
    while (i<job->bytes && n<60 && job->input[i]!='\n') {
      B c=job->input[i++];
      text[n++]=c<32?' ':c;
      if (c>=128 && i<job->bytes) text[n++]=job->input[i++];
    }
    text[n]=0;
    logline(text);
    if (i<job->bytes && job->input[i]=='\n') ++i;
  }
  if (!job->bytes) logline("Empty result");
  if (i<job->bytes) logline("More lines available / job ID open");
}
static int flowCommand(char *s) {
  if (starts((B *)s,"flow ")) { flowSubmit(s+5,0);return 1; }
  if (starts((B *)s,"echo ")) { flowSubmit(s+5,1);return 1; }
  if (starts((B *)s,"cat ")) {
    for (char *p=s+4;*p;p++) if (*p=='|') { flowSubmit(s+4,0);return 1; }
    return 0;
  }
  if (eq(s,"flow")) {
    logline("flow FILE | grep TEXT | sort | uniq -c > NEWFILE");
    logline("echo TEXT | upper | wc -m     (up to 8 filters)");
    logline("reject TEXT / head N / tail N / reverse / nl / lower");
    logline("sort -r / wc [-l,-w,-c,-m] / jobs / job ID save NAME");
    logline("job ID show | open | pause | resume | cancel | drop");
    return 1;
  }
  if (eq(s,"jobs")) {
    U n=0;
    for (U i=0;i<FLOW_LIMIT;i++) if (flowOwn(flowJobs+i)) {
      flowMessage(flowJobs+i,flowState(flowJobs+i));
      ++n;
    }
    if (!n) logline("No jobs");
    return 1;
  }
  if (!starts((B *)s,"job ")) return 0;
  char buffer[LINE];
  copy(buffer,s+4);
  char *t=buffer;
  U id=decimal(word(&t));
  char *op=word(&t);
  for (U i=0;i<FLOW_LIMIT;i++) {
    FlowJob *job=flowJobs+i;
    if (!flowOwn(job) || job->id!=id) continue;
    if (*t && !eq(op,"save")) logline("Unexpected argument");
    else if (eq(op,"drop") || eq(op,"cancel")) { flowMessage(job,"removed");flowDrop(job); }
    else if (!job->ready && (eq(op,"pause") || eq(op,"resume"))) {
      job->paused=eq(op,"pause");
      flowMessage(job,flowState(job));
    } else if (!*op || eq(op,"status")) {
      logCount("Completed filters  ",job->stage);
      logCount("Bytes              ",job->bytes);
      if (!job->ready && flowTasks[i].space) a4Log("Worker PID         ",job->request.pid);
      flowMessage(job,flowState(job));
    } else if (!job->ready || job->status) flowMessage(job,flowState(job));
    else if (eq(op,"show")) flowShow(job);
    else if (eq(op,"open")) {
      if (!nativeCreate(NATIVE_REPORT,-1,0,(char *)job->input)) logline("Cannot open a result window");
    } else if (eq(op,"save")) {
      if (flowTarget(job,t) && flowSave(job)) { flowMessage(job,"saved");flowDrop(job); }
      else { job->plan.target[0]=0;flowMessage(job,"not saved / result retained"); }
    } else logline("Unknown job operation / type flow");
    return 1;
  }
  logline("No such job");
  return 1;
}
#endif
