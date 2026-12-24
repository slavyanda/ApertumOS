// Reuse the production AFS4 formatter, profile logic and commit path. Model
// process completion separately to inject allocation, protocol and I/O faults.
#include "native_text.h"
#include "native/flow_ops.h"
enum { LINE=768,PAGE_BYTES=4096,PAGE_LIMIT=10000,PTE_WRITE=2,
       NATIVE_BATCH=12,NATIVE_QUANTUM=32 };
static L nxBit=1ULL<<63;
static U userApCount=3;
static int lock;
static int starts(B *p,char *s) { return !strncmp((char *)p,s,strlen(s)); }
static int decimal(char *s) {
  int n=0;
  if (!*s) return -1;
  for (;*s;s++) {
    if (*s<'0' || *s>'9' || n>10000000) return -1;
    n=n*10+*s-'0';
  }
  return n;
}
static void logCount(char *label,int count) { (void)label;(void)count; }
static int nativeCreate(U kind,int inode,void *package,const char *initial) {
  assert(kind==NATIVE_REPORT && inode==-1 && !package && !strcmp(initial,"TEST\n"));
  return 1;
}
static int flowEnabled(void) { return 1; }
#define NATIVE_EMBED(x)
#define NATIVE_IMAGE(x) 1
typedef struct {
  B package[4096],data[4096],*input,*output;
  U *temp,pages;
} FlowSpace;
typedef struct { FlowSpace *space; struct { L cx,r8,r9; } regs; } NativeTask;
static int stopAfter,attempts,heldPages,heldTasks,mode;
static void *newPages(U pages,U align,U top) {
  assert(pages && align==1 && top==PAGE_LIMIT);
  if (++attempts==stopAfter) return NULL;
  U *p=calloc(1,sizeof *p+PAGE_BYTES*pages);
  assert(p);
  *p=pages;
  heldPages+=pages;
  return p+1;
}
static void dropPages(void *data) {
  U *p=(U *)data-1;
  for (U j=0;j<*p*PAGE_BYTES;j++) assert(!((B *)data)[j]);
  heldPages-=*p;
  free(p);
}
static int nativeStart(NativeTask *t,int image) {
  assert(!t->space && image==1);
  if (++attempts==stopAfter) return 0;
  t->space=calloc(1,sizeof(FlowSpace));
  assert(t->space);
  ++heldTasks;
  return 1;
}
static void nativeDrop(NativeTask *t) {
  if (t->space) { --heldTasks; free(t->space); }
  *t=(NativeTask){0};
}
static L userVA(U i) { return (L)i<<12; }
static void userMap(FlowSpace *s,U i,B *base,U count,L flags) {
  assert(base && count);
  if (i==APF_INPUT) { assert(flags==nxBit && count==32);s->input=base; }
  else if (i==APF_OUTPUT) { assert(flags==(nxBit|PTE_WRITE) && count==32);s->output=base; }
  else {
    assert(i==APF_TEMP && flags==(nxBit|PTE_WRITE) && count<=256);
    s->temp=(U *)base;
    s->pages=count;
  }
}
static void nativeRunGroup(NativeTask *tasks,U ready,int *traps,U budget) {
  assert(budget==1 && ready && ready<256);
  for (U i=0;i<8;i++) if (ready&(1u<<i)) {
    FlowSpace *s=tasks[i].space;
    ApFlow *f=(ApFlow *)s->package;
    assert(s && s->input && s->output && s->input!=s->output);
    assert(tasks[i].regs.cx==userVA(APF_INPUT) && tasks[i].regs.r8==userVA(APF_OUTPUT));
    assert(f->words<=s->pages*(PAGE_BYTES/4));
    if (mode==1) { traps[i]=NATIVE_QUANTUM;continue; }
    if (mode==2) { traps[i]=14;continue; }
    traps[i]=0;
    ApFlowReply *r=(ApFlowReply *)s->data;
    flowTransform(r,f,s->input,s->output,s->temp);
    if (mode==3) r->bytes=CAP;
    if (mode==4) r->job++;
    if (mode==5) s->output[0]=0;
  }
}
#include "flow_service.h"
static int testFlow(Drive *d) {
  fs.profiles.tag=PROFILE_TAG;
  strcpy(fs.profiles.user[0].name,"alice");
  assert(syncVolume());
  int first=1;
  while (nodes[first].type) ++first;
  fs.profiles.home[0]=(Home){.note=first};
  strcpy(fs.profiles.user[1].name,"bob");
  assert(syncVolume());
  assert(flowCommand("echo test|upper") && flowPoll());
  assert(flowCommand("job 1 open") && flowCommand("job 1 drop"));
  assert(!heldPages && !heldTasks);
  assert(flowCommand("echo test|upper|sort > shared"));
  assert(flowCommand("echo two|lower > local"));
  assert(flowCommand("echo excess") && starts((B *)result,"Job limit"));
  assert(flowCommand("job 2 pause"));
  assert(flowPoll() && resolve("local")>0 && resolve("shared")==-1);
  assert(flowCommand("job 2 resume"));
  assert(selectProfile(1));
  assert(flowCommand("job 2 cancel") && eq(result,"No such job"));
  assert(flowCommand("echo bob|lower > shared"));
  assert(flowPoll() && flowJobs[0].stage==1);
  assert(!flowPoll() && flowJobs[0].ready && !flowJobs[0].announced);
  assert(eq(files[resolve("shared")],"bob\n"));
  assert(selectProfile(0));
  lock=3;
  assert(!flowPoll() && resolve("shared")==-1);
  lock=0;
  assert(flowPoll() && eq(files[resolve("shared")],"TEST\n"));
  assert(!heldPages && !heldTasks);
  // A name collision that occurs after launch, or an inode reused in
  // place of an output directory, cannot retarget the original grant.
  assert(flowCommand("echo old > next"));
  fsCmd("write","next","existing","");
  assert(flowPoll() && eq(files[resolve("next")],"existing"));
  assert(flowJobs[0].ready && !flowJobs[0].plan.target[0]);
  flowDropUser(0);
  int dir=create(ROOT,"folder",DIR);
  assert(dir>0 && syncVolume() && flowCommand("echo contents > folder/file"));
  assert(recycle(dir));
  purge(dir);
  assert(create(ROOT,"folder",DIR)==dir && syncVolume());
  assert(flowPoll() && resolve("folder/file")==-1);
  flowDropUser(0);
  for (int fault=1;fault<=4;fault++) {
    attempts=0;stopAfter=fault;
    assert(flowCommand("echo fail|sort > result"));
    flowPoll();
    assert(attempts==stopAfter && resolve("result")==-1);
    flowDropUser(0);
    assert(!heldPages && !heldTasks);
  }
  stopAfter=0;
  for (mode=1;mode<=5;mode++) {
    assert(flowCommand("echo fail | upper > result"));
    for (U j=0;j<FLOW_BUDGET;j++) flowPoll();
    assert(flowJobs[0].status==(mode==1?APF_TIMEOUT:APF_FAULT));
    assert(resolve("result")==-1);
    flowDropUser(0);
    assert(!heldPages && !heldTasks);
  }
  mode=0;
  for (U i=1;i<=4;i++) {
    assert(flowCommand("echo test|upper > result"));
    writes=0;failWrite=i;
    assert(flowPoll() && ioError && writes==i && resolve("result")==-1);
    assert(flowJobs[0].ready && eq((char *)flowJobs[0].input,"TEST\n"));
    failWrite=0;
    flowDropUser(0);
    restart(d);
    assert(selectProfile(0) && resolve("result")==-1 && !heldTasks && !heldPages);
  }
  // An owner logout releases all of its jobs even in the middle of a slice.
  assert(flowCommand("echo bye | sort"));
  mode=1;
  assert(!flowPoll() && heldPages && heldTasks==1);
  flowDropUser(1);
  assert(heldTasks==1);
  flowDropUser(0);
  assert(!heldPages && !heldTasks);
  puts("PASS APF1 concurrent users, lock, resume, logout, ABA, 4 OOM, timeout, faults and 4 torn saves");
  return 0;
}
