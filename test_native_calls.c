// Test the privileged APC1 boundary with controlled inode reuse and I/O loss.
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { COUNT=12, CAP=131072, INBOX=COUNT-2, ROOT=COUNT, TXT=1, BUILTIN=2, A1_END=6, APP_END=10 };
static char files[COUNT][CAP];
typedef struct { char name[256]; U type,parent,flags; } Node;
static Node nodes[COUNT];
static U nodeSerial[COUNT];
static B changed[COUNT];
typedef struct { U pid,paused,halted,steps; L wake; } Process;
static Process proc[APP_END];
static struct { int active; } win[APP_END];
static struct { struct { struct { char name[16]; } user[4]; } profiles; } fs;
static int currentUid,failAt,syncs;
static U frameFree=2048,frameTotal=4096;
static L runtimeClock=501;
static char *title[APP_END];
static int profiled(void) { return 1; }
static int hidden(int i) { return nodes[i].flags; }
static int eq(const char *a,const char *b) { return !strcmp(a,b); }
static void copy(char *a,const char *b) { strcpy(a,b); }
static U length(const char *s) { return strlen(s); }
static int idByName(int dir,const char *name) {
  for (int i=0;i<INBOX;++i)
    if (nodes[i].type && !hidden(i) && nodes[i].parent==(U)dir && eq(nodes[i].name,name)) return i;
  return -1;
}
static int create(int dir,const char *name,int type) {
  assert(dir==ROOT && type==TXT && idByName(dir,name)<0);
  for (int i=1;i<INBOX;++i) if (!nodes[i].type) {
    nodes[i].type=type;
    nodes[i].parent=dir;
    copy(nodes[i].name,name);
    files[i][0]=0;
    return i;
  }
  return -1;
}
static void erase(int i) {
  nodes[i]=(Node){0};
  nodeSerial[i]++;
  changed[i]=0;
  memset(files[i],0,CAP);
}
static int syncVolume(void) {
  if (++syncs==failAt) return 0;
  memset(changed,0,COUNT);
  return 1;
}
static void listDir(void) {}
#include "native_text.h"
typedef struct { U sender,word; } A1Message;
static A1Message pending;
static U messageSend(Process *src,U pid,U word) {
  if (pid!=src->pid || pending.sender) return 0;
  pending=(A1Message){src->pid,word};
  return 1;
}
static A1Message messageReceive(Process *p) {
  A1Message m=pending;
  if (m.sender) assert(m.sender==p->pid);
  pending=(A1Message){0};
  return m;
}
#include "native_calls.h"

static B snapshot[CAP];
static ApCall request;
static Process process={.pid=125};

static NativePort port(U kind,int inode) {
  return (NativePort){.kind=kind,.uid=1,.caps=nativeRights(kind),.inode=inode,
                      .serial=inode<0?0:nodeSerial[inode],.missing=inode<0,.snapshot=snapshot};
}
static U invoke(NativePort *p,U op,U a,const char *s) {
  request=(ApCall){.version=AP_VERSION,.op=op,.arg={a}};
  if (s) {
    request.bytes=strlen(s);
    memcpy(request.data,s,request.bytes);
  }
  return nativeDispatch(p,&process,&request);
}

static void fileTests(void) {
  NativePort p=port(NATIVE_JOURNAL,-1);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_OK);
  U f=request.arg[0];
  assert(f && invoke(&p,AP_APPEND,f+1,"x")==AP_STALE);
  assert(invoke(&p,AP_APPEND,f,"")==AP_BAD);
  assert(invoke(&p,AP_APPEND,f,"embedded\nnewline")==AP_BAD);
  assert(invoke(&p,AP_APPEND,f,"\xd0")==AP_BAD);
  failAt=syncs+2;
  assert(invoke(&p,AP_APPEND,f,"aborted")==AP_IO && p.missing);
  assert(idByName(ROOT,"journal.txt")==-1);
  assert(invoke(&p,AP_APPEND,f,"Привет")==AP_OK);
  int i=p.inode;
  assert(i>0 && eq(files[i],"Привет\n"));
  failAt=syncs+2;
  assert(invoke(&p,AP_APPEND,f,"aborted")==AP_IO);
  assert(eq(files[i],"Привет\n") && !changed[i]);
  assert(invoke(&p,AP_READ,f,NULL)==AP_OK && eq((char *)snapshot,files[i]));
  assert(invoke(&p,AP_CLOSE,f,NULL)==AP_OK && !snapshot[0]);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_OK && request.arg[0]!=f);
  assert(invoke(&p,AP_READ,f,NULL)==AP_STALE);
  f=p.handle;
  NativePort viewer=port(NATIVE_VIEWER,i);
  assert(invoke(&viewer,AP_SEND,100,NULL)==AP_DENIED);
  assert(invoke(&p,AP_RECEIVE,0,NULL)==AP_DENIED);
  assert(invoke(&viewer,AP_OPEN,0,NULL)==AP_OK);
  assert(invoke(&viewer,AP_APPEND,viewer.handle,"forbidden")==AP_DENIED);
  viewer.caps|=AP_RIGHT_APPEND;
  assert(invoke(&viewer,AP_APPEND,viewer.handle,"forged")==AP_DENIED);
  viewer.caps=nativeRights(NATIVE_VIEWER);
  currentUid=0;
  assert(invoke(&p,AP_APPEND,f,"other user")==AP_DENIED);
  currentUid=-1;
  assert(invoke(&viewer,AP_READ,viewer.handle,NULL)==AP_DENIED);
  currentUid=1;
  copy(nodes[i].name,"saved.txt");
  assert(invoke(&p,AP_APPEND,f,"renamed")==AP_STALE);
  nodes[i].flags=1;
  assert(invoke(&viewer,AP_READ,viewer.handle,NULL)==AP_STALE);
  erase(i);
  assert(create(ROOT,"journal.txt",TXT)==i);
  copy(files[i],"new");
  assert(invoke(&p,AP_APPEND,f,"reused")==AP_STALE);
  assert(invoke(&viewer,AP_READ,viewer.handle,NULL)==AP_STALE);
  assert(eq(files[i],"new"));
  p=port(NATIVE_JOURNAL,i);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_OK);
  assert(invoke(&p,AP_APPEND,p.handle,"line")==AP_OK && eq(files[i],"new\nline\n"));
  memset(files[i],'x',CAP-1);
  files[i][CAP-1]=0;
  assert(invoke(&p,AP_APPEND,p.handle,"a")==AP_FULL);
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_OK && request.arg[0]==CAP-1);
}

int main(void) {
  currentUid=1;
  copy(fs.profiles.user[1].name,"alex");
  fileTests();
  NativePort p=port(NATIVE_MONITOR,-1);
  assert(invoke(&p,AP_DESCRIBE,0,NULL)==AP_OK);
  ApIdentity *r=(ApIdentity *)request.data;
  assert(r->uid==1 && r->pid==125 && eq(r->login,"alex"));
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_DENIED);
  for (int i=BUILTIN;i<APP_END;++i) {
    title[i]="Монитор процессов";
    win[i].active=1;
    proc[i].pid=100+i;
    proc[i].wake=502;
  }
  assert(invoke(&p,AP_TOP,0,NULL)==AP_OK);
  ApSnapshot *list=(ApSnapshot *)request.data;
  assert(list->count==APP_END-BUILTIN && list->tasks[0].state==1 && list->tasks[7].pid==109);
  request=(ApCall){.version=AP_VERSION,.op=AP_SEND,.arg={process.pid,~0u,42}};
  assert(nativeDispatch(&p,&process,&request)==AP_BAD);
  request.arg[2]=0;
  assert(nativeDispatch(&p,&process,&request)==AP_OK && request.arg[0]==1);
  assert(invoke(&p,AP_SEND,process.pid,NULL)==AP_OK && request.arg[0]==0);
  assert(invoke(&p,AP_RECEIVE,0,NULL)==AP_OK && request.arg[0]==process.pid && request.arg[1]==~0u);
  assert(invoke(&p,AP_RECEIVE,0,NULL)==AP_OK && request.arg[0]==0 && request.arg[1]==0);
  for (U i=0;i<NATIVE_EVENTS+16;++i) nativeQueue(&p,80+i);
  assert(p.count==NATIVE_EVENTS);
  for (U i=0;i<NATIVE_EVENTS;++i) {
    assert(invoke(&p,AP_WAIT,0,NULL)==AP_OK && request.arg[0]==80+i);
  }
  nativeQueue(&p,AP_SCROLL|1);
  nativeQueue(&p,AP_SCROLL|54);
  assert(p.count==1 && nativeDequeue(&p)==(AP_SCROLL|54));
  assert(invoke(&p,AP_WAIT,6001,NULL)==AP_BAD);
  assert(invoke(&p,AP_WAIT,10,NULL)==AP_OK && p.pending && process.wake==511);
  request=(ApCall){.version=AP_VERSION,.op=AP_PRESENT,.bytes=sizeof(ApView)};
  ApView *v=(ApView *)request.data;
  copy(v->row[0].text,"test");
  assert(nativeDispatch(&p,&process,&request)==AP_OK);
  request.bytes=sizeof *v;
  v->lines=AP_VISIBLE;
  v->first=1;
  assert(nativeDispatch(&p,&process,&request)==AP_BAD);
  v->first=0;
  v->row[0].color=4;
  assert(nativeDispatch(&p,&process,&request)==AP_BAD);
  v->row[0].color=0;
  memset(v->row[0].text,'q',AP_LINE);
  assert(nativeDispatch(&p,&process,&request)==AP_BAD && eq(p.view.row[0].text,"test"));
  assert(invoke(&p,~0u,0,NULL)==AP_BAD);
  request.op=AP_TOP;
  request.bytes=~0u;
  assert(nativeDispatch(&p,&process,&request)==AP_BAD);
  request.bytes=0;
  request.version=0;
  assert(nativeDispatch(&p,&process,&request)==AP_BAD);
  puts("PASS APC1 permissions, stale descriptors, file rollback, input and bounded replies");
}
