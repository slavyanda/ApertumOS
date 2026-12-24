// Test the privileged APC1 boundary with controlled inode reuse and I/O loss.
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { COUNT=12, CAP=131072, INBOX=COUNT-2, APPS=COUNT-1, ROOT=COUNT, TXT=1, BUILTIN=2, A1_END=6, APP_END=10 };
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
enum { PAGE_BYTES=4096, PTE_WRITE=2, PAGE_LIMIT=4096 };
typedef struct { L pt[512]; } UserSpace;
static UserSpace space;
static L nxBit=1ULL<<63;
#include "native/surface.h"
static B pool[2][APG_PAGES*PAGE_BYTES] __attribute__((aligned(4096)));
static U allocated[2];
static int noMemory;
static void *newPages(U count,U align,U ceiling) {
  assert(align==1 && ceiling==PAGE_LIMIT && count && count<=APG_PAGES);
  if (noMemory!=1) for (int j=0;j<(noMemory==2?1:2);j++) if (!allocated[j]) {
    allocated[j]=count;
    return pool[j];
  }
  return 0;
}
static void dropPages(void *data) {
  for (int j=0;j<2;j++) if (data==pool[j]) {
    assert(allocated[j]);
    for (U i=0;i<allocated[j]*PAGE_BYTES;i++) assert(!pool[j][i]);
    for (int i=0;i<512;i++) assert(!space.pt[i]);
    allocated[j]=0;
    return;
  }
  assert(0);
}
static void userMap(UserSpace *s,U index,B *p,U pages,L flags) {
  assert(s==&space && flags==(index==APG_PAGE?(nxBit|2):nxBit) && index+pages<=512);
  for (U i=0;i<pages;i++) {
    assert(!s->pt[index+i]);
    s->pt[index+i]=(L)(p+i*PAGE_BYTES)|5|flags;
  }
}
#include "native_calls.h"
static U nativeHeap(NativePort *p,ApCall *q) {
  assert(p->uid==(U)currentUid && p->space && q->op==AP_HEAP_INFO);
  return AP_OK;
}
static U unitClientCall(NativePort *p,Process *process,ApCall *q) {
  assert(p->kind==NATIVE_APX_CLIENT && process && q && q->op==AP_UNIT_INFO);
  return AP_OK;
}
static U nativeState(NativePort *p,Process *process,ApCall *q) {
  assert(p->kind==NATIVE_APX_STATE && process && q && q->op==AP_STATE_LOAD);
  return AP_OK;
}
static U searchRequest(NativePort *p,Process *proc,ApCall *q) {
  assert(p->kind==NATIVE_FINDER && proc && q && q->op==AP_FIND);
  return AP_OK;
}
static void nativeUsage(ApSnapshot *list) {
  list->online=4;
  list->privatePages[0]=14;
}

static ApCall request;
static Process process={.pid=125};

static NativePort port(U kind,int inode) {
  return (NativePort){.kind=kind,.uid=1,.caps=nativeRights(kind),.inode=inode,
                      .serial=inode<0?0:nodeSerial[inode],.missing=inode<0,.space=&space};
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
  assert(invoke(&p,AP_READ,f,NULL)==AP_OK && eq((char *)p.snapshot,files[i]));
  assert(p.snapshotPages==1 && space.pt[AP_FILE_PAGE]==((L)p.snapshot|nxBit|5));
  assert(invoke(&p,AP_CLOSE,f,NULL)==AP_OK && !p.snapshot && !p.snapshotPages);
  assert(!space.pt[AP_FILE_PAGE] && !allocated[0] && !allocated[1]);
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
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_OK && p.snapshotPages==1);
  B *old=p.snapshot;
  memset(files[i],'x',CAP-1);
  files[i][CAP-1]=0;
  assert(invoke(&p,AP_APPEND,p.handle,"a")==AP_FULL);
  noMemory=1;
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_FULL && p.snapshot==old);
  assert(eq((char *)old,"new\nline\n") && p.snapshotPages==1);
  noMemory=0;
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_OK && request.arg[0]==CAP-1);
  assert(p.snapshotPages==CAP/PAGE_BYTES && p.snapshot!=old && !p.snapshot[CAP-1]);
  assert(!space.pt[AP_FILE_PAGE-1] && !space.pt[AP_FILE_PAGE+CAP/PAGE_BYTES]);
  for (int i=0;i<CAP/PAGE_BYTES;i++)
    assert(space.pt[AP_FILE_PAGE+i]==((L)(p.snapshot+i*PAGE_BYTES)|nxBit|5));
  files[i][PAGE_BYTES]=0;
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_OK && p.snapshotPages==2);
  assert(!space.pt[AP_FILE_PAGE+2] && !p.snapshot[PAGE_BYTES]);
  files[i][PAGE_BYTES-1]=0;
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_OK && p.snapshotPages==1);
  assert(!space.pt[AP_FILE_PAGE+1] && !p.snapshot[PAGE_BYTES-1]);
  files[i][0]=(char)255;
  assert(invoke(&p,AP_READ,p.handle,NULL)==AP_BAD && !p.snapshot && !p.snapshotPages);
  assert(!space.pt[AP_FILE_PAGE] && !allocated[0] && !allocated[1]);
  assert(invoke(&p,AP_CLOSE,p.handle,NULL)==AP_OK);
  assert(!nativeSnapshotSize(&p,CAP+1));
  puts("PASS APC1 snapshot growth, shrink, exhaustion, revoke and zeroization");
}

static U paintRect(NativePort *p,ApRect r) {
  request=(ApCall){.version=AP_VERSION,.op=AP_BLIT,.bytes=sizeof r};
  memcpy(request.data,&r,sizeof r);
  return nativeDispatch(p,&process,&request);
}

static void testSurface(void) {
  NativePort p=port(NATIVE_APX_GRAPHICS,-1);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_STATE_LOAD,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_SEND,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_FIND,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_SURFACE_CREATE,1,NULL)==AP_BAD);
  assert(invoke(&p,AP_SURFACE_DROP,0,NULL)==AP_MISSING);
  assert(paintRect(&p,(ApRect){0,0,1,1})==AP_MISSING);
  for (noMemory=1;noMemory<=2;noMemory++) {
    assert(invoke(&p,AP_SURFACE_CREATE,0,NULL)==AP_FULL);
    assert(!p.surface.front && !p.surface.pixels && !allocated[0] && !allocated[1]);
  }
  noMemory=0;
  space.pt[APG_PAGE+3]=5;
  assert(invoke(&p,AP_SURFACE_CREATE,0,NULL)==AP_BAD);
  space.pt[APG_PAGE+3]=0;
  assert(invoke(&p,AP_SURFACE_CREATE,0,NULL)==AP_OK);
  const ApSurface *info=(const ApSurface *)request.data;
  assert(request.bytes==sizeof *info && info->version==APG_VERSION &&
         info->page==APG_PAGE && info->width==560 && info->height==240 && info->stride==560);
  assert(invoke(&p,AP_SURFACE_CREATE,0,NULL)==AP_BAD);
  U *pixels=p.surface.pixels,*front=p.surface.front;
  assert(pixels!=front && !space.pt[APG_PAGE-1] && !space.pt[APG_PAGE+APG_PAGES]);
  for (U j=0;j<APG_PAGES;j++) {
    assert(space.pt[APG_PAGE+j]==(((L)pixels+j*PAGE_BYTES)|7|nxBit));
  }
  for (U j=0;j<APG_W*APG_H;j++) pixels[j]=0xce000000u+j;
  ApRect invalid[]={{0,0,0,1},{1,0,1,0},{~0u,0,1,1},{0,~0u,1,1},
       {1,1,~0u,1},{0,1,1,~0u},{0,0,561,1},{0,239,560,2}};
  for (U j=0;j<sizeof invalid/sizeof invalid[0];j++) assert(paintRect(&p,invalid[j])==AP_BAD);
  assert(paintRect(&p,(ApRect){3,5,557,235})==AP_OK);
  for (U j=0;j<APG_W*APG_H;j++) assert(front[j]==(j%APG_W>=3 && j/APG_W>=5?j:0));
  assert(paintRect(&p,(ApRect){0,0,APG_W,APG_H})==AP_OK);
  memset(pixels,0xff,APG_PAGES*PAGE_BYTES);
  for (U j=0;j<APG_W*APG_H;j++) assert(front[j]==j);
  assert(invoke(&p,AP_SURFACE_DROP,0,NULL)==AP_OK);
  assert(!p.surface.front && !p.surface.pixels && !allocated[0] && !allocated[1]);
  puts("PASS APG1 graphics, guards, private front buffer, clipping, allocation failures and scrub");
}

#include "native/channel_text.h"
static U chInvoke(int a,U op,U token,U bytes) {
  request=(ApCall){.version=AP_VERSION,.op=op,.arg={token},.bytes=bytes};
  for (U j=0;j<bytes && j<AP_TEXT;j++) request.data[j]=j*19+3;
  return nativeDispatch(nativePorts+(a-A1_END),proc+a,&request);
}
static void channelTests(void) {
  int a=A1_END,b=a+1,c=b+1;
  currentUid=1;
  for (int j=a;j<=c;j++) {
    proc[j]=(Process){.pid=100+j};
    win[j].active=1;
  }
  NativePort *x=nativePorts,*y=x+1,*z=y+1;
  *x=port(NATIVE_TALK,-1);
  *y=port(NATIVE_APX_CHANNEL,-1);
  *z=port(NATIVE_APX_IPC,-1);
  assert(!channelPair(a,a) && !channelPair(a,c) && !channelPair(a,-1));
  assert(chInvoke(c,AP_CHANNEL_INFO,0,0)==AP_DENIED);
  assert(chInvoke(b,AP_RECEIVE,0,0)==AP_DENIED);
  assert(chInvoke(b,AP_STATE_LOAD,0,0)==AP_DENIED);
  assert(chInvoke(b,AP_CHANNEL_INFO,0,0)==AP_MISSING);
  assert(chInvoke(a,AP_WAIT,0,0)==AP_OK && proc[a].wake);
  y->uid=2;
  assert(!channelPair(a,b));
  y->uid=1;
  assert(channelPair(a,b) && !channelPair(a,b));
  assert(!proc[a].wake && nativeDequeue(x)==AP_CHANNEL_EVENT && nativeDequeue(y)==AP_CHANNEL_EVENT);
  x->pending=0;
  assert(chInvoke(a,AP_CHANNEL_INFO,0,0)==AP_OK && request.arg[1]==proc[b].pid);
  U token=request.arg[0];
  assert(token && !request.arg[2] && request.arg[3]==APM_DEPTH);
  assert(chInvoke(b,AP_CHANNEL_SEND,token,0)==AP_BAD);
  assert(chInvoke(b,AP_CHANNEL_SEND,token,APM_MAX+1)==AP_BAD);
  assert(chInvoke(a,AP_CHANNEL_READ,token,0)==AP_BUSY);
  assert(chInvoke(a,AP_CHANNEL_SEND,0,1)==AP_STALE);
  request=(ApCall){.version=AP_VERSION,.op=AP_CHANNEL_SEND,.arg={token,123},.bytes=5};
  assert(nativeDispatch(x,proc+a,&request)==AP_BAD);
  request.arg[1]=0;
  assert(nativeDispatch(x,proc+b,&request)==AP_DENIED);
  currentUid=2;
  assert(chInvoke(a,AP_CHANNEL_SEND,token,1)==AP_DENIED && channelPeer(a)<0);
  currentUid=1;
  proc[b].pid++;
  assert(chInvoke(a,AP_CHANNEL_SEND,token,1)==AP_STALE);
  proc[b].pid--;
  for (U i=0;i<APM_DEPTH;++i) {
    assert(chInvoke(a,AP_CHANNEL_SEND,token,APM_MAX-i)==AP_OK && request.arg[0]==i+1);
    memset(&request,0,sizeof request);
  }
  assert(chInvoke(a,AP_CHANNEL_SEND,token,1)==AP_FULL);
  assert(chInvoke(b,AP_CHANNEL_INFO,0,0)==AP_OK && request.arg[2]==APM_DEPTH);
  assert(chInvoke(b,AP_WAIT,0,0)==AP_OK && request.arg[0]==AP_CHANNEL_EVENT);
  assert(chInvoke(a,AP_WAIT,0,0)==AP_OK && proc[a].wake);
  for (U i=0;i<APM_DEPTH;++i) {
    assert(chInvoke(b,AP_CHANNEL_READ,token,0)==AP_OK && request.arg[0]==i+1);
    assert(request.arg[1]==proc[a].pid && request.bytes==APM_MAX-i);
    for (U j=0;j<request.bytes;j++) assert(request.data[j]==(B)(j*19+3));
    for (U j=0;j<sizeof(NativePacket);j++) assert(!((B *)(y->channel.queue+i))[j]);
  }
  assert(!proc[a].wake && nativeDequeue(x)==AP_CHANNEL_EVENT);
  assert(chInvoke(a,AP_CHANNEL_SEND,token,1024)==AP_OK);
  assert(chInvoke(b,AP_CHANNEL_SEND,token,1024)==AP_OK);
  win[a].active=0;
  assert(channelCut(a) && !channelCut(a));
  for (U j=0;j<sizeof(NativeChannel);j++) {
    assert(!((B *)&x->channel)[j] && !((B *)&y->channel)[j]);
  }
  win[a].active=1;
  assert(channelPair(b,a));
  assert(chInvoke(a,AP_CHANNEL_SEND,token,1)==AP_STALE);
  assert(chInvoke(a,AP_CHANNEL_CLOSE,token,0)==AP_STALE);
  token=x->channel.token;
  assert(chInvoke(a,AP_CHANNEL_CLOSE,token,0)==AP_OK && !y->channel.token);
  channelSerial=~0u;
  assert(!channelPair(a,b));
  channelSerial=0;
  B text[]="abc123 ёяпривЕт";
  assert(packetLine(text,sizeof text-1) && !packetLine(text,sizeof text));
  assert(!packetLine((B *)"\n",1) && !packetLine((B *)"\xd0",1));
  packetUpper(text,sizeof text-1);
  assert(!strcmp((char *)text,"ABC123 ЁЯПРИВЕТ"));
  puts("PASS APM1 token lifetime, identity, queue pressure, wakeups, clearing and Cyrillic");
}

static U saveDraft(NativePort *p,U rev,U bytes) {
  request=(ApCall){.version=AP_VERSION,.op=AP_DOC_SAVE,.arg={rev,bytes}};
  return nativeDispatch(p,&process,&request);
}
static void documentTests(void) {
  assert(documentText((const B *)"a\tb\r\n",5) && !documentText((const B *)"x\0z",3));
  assert(!documentText((const B *)"\xd0\t\x9f",3));
  NativePort drag={0};
  nativeQueue(&drag,APT_POINT|3);
  for (int j=0;j<800;j++) nativeQueue(&drag,APT_POINT|APT_DRAG|APT_SHIFT|(j%54));
  assert(drag.count==2 && nativeDequeue(&drag)==(APT_POINT|3));
  assert(nativeDequeue(&drag)==(APT_POINT|APT_DRAG|APT_SHIFT|(799%54)));
  int i=create(ROOT,"selected.txt",TXT);
  assert(i>0);
  copy(files[i],"base");
  currentUid=1;
  NativePort p=port(NATIVE_APX_READER,-1);
  assert(!documentBind(&p,-1,&space) && documentBind(&p,i,&space));
  for (noMemory=1;noMemory<=2;noMemory++)
    assert(invoke(&p,AP_DOC_LOAD,0,NULL)==AP_FULL && !allocated[0] && !allocated[1]);
  noMemory=0;
  assert(invoke(&p,AP_DOC_LOAD,0,NULL)==AP_OK);
  ApDocument *info=(ApDocument *)request.data;
  assert(info->page==APT_PAGE && info->revision==1 && !info->writable && info->bytes==4);
  assert(space.pt[APT_PAGE]==((L)p.document.draft|nxBit|7));
  for (U j=0;j<512;j++) if (j<APT_PAGE || j>=APT_PAGE+APT_MAP) assert(!space.pt[j]);
  copy((char *)p.document.draft,"attempt");
  assert(saveDraft(&p,1,7)==AP_DENIED && eq(files[i],"base"));
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_DENIED && invoke(&p,AP_TOP,0,NULL)==AP_DENIED);
  documentDrop(&p);
  p=port(NATIVE_APX_WRITER,-1);
  nodes[i].parent=INBOX;
  assert(!documentBind(&p,i,&space));
  nodes[i].parent=ROOT;
  assert(documentBind(&p,i,&space) && invoke(&p,AP_DOC_LOAD,0,NULL)==AP_OK);
  assert(info->writable && info->bytes==4 && eq((char *)p.document.draft,"base"));
  assert(saveDraft(&p,0,3)==AP_STALE && saveDraft(&p,1,CAP)==AP_BAD);
  assert(invoke(&p,AP_DOC_LOAD,0,NULL)==AP_STALE);
  p.document.draft[0]=0;
  assert(saveDraft(&p,1,4)==AP_BAD);
  copy((char *)p.document.draft,"draft");
  copy(files[i],"other");
  assert(saveDraft(&p,1,5)==AP_STALE && eq(files[i],"other") && eq((char *)p.document.draft,"draft"));
  assert(invoke(&p,AP_DOC_LOAD,1,NULL)==AP_OK && info->revision==2);
  assert(eq((char *)p.document.draft,"other"));
  copy((char *)p.document.draft,"private");
  request=(ApCall){.version=AP_VERSION,.op=AP_DOC_PAINT,.arg={2},.bytes=sizeof(ApDocumentView)};
  ApDocumentView *v=(ApDocumentView *)request.data;
  v->marks.bytes=7;
  v->marks.selection[0].to=APT_COLS+1;
  assert(nativeDispatch(&p,&process,&request)==AP_BAD && !p.document.painted);
  v->marks.selection[0].to=5;
  assert(nativeDispatch(&p,&process,&request)==AP_OK && p.document.painted && p.document.dirty);
  currentUid=0;
  assert(saveDraft(&p,2,7)==AP_DENIED);
  currentUid=1;
  failAt=syncs+2;
  assert(saveDraft(&p,2,7)==AP_IO && !changed[i] && eq(files[i],"other"));
  assert(saveDraft(&p,2,7)==AP_BUSY);
  runtimeClock+=10;
  assert(saveDraft(&p,2,7)==AP_OK && !p.document.dirty && eq(files[i],"private"));
  assert(info->revision==3 && !strcmp(info->name,"selected.txt"));
  runtimeClock+=10;
  nodes[i].flags=1;
  assert(saveDraft(&p,3,5)==AP_STALE);
  nodes[i].flags=0;
  copy(nodes[i].name,"new.txt");
  assert(saveDraft(&p,3,5)==AP_STALE);
  erase(i);
  assert(create(ROOT,"selected.txt",TXT)==i);
  assert(saveDraft(&p,3,5)==AP_STALE && !*files[i]);
  documentDrop(&p);
  assert(!allocated[0] && !allocated[1]);
  puts("PASS APT1 file grants, conflicts, failed save, revocation, stale inode and page clearing");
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
  assert(list->online==4 && list->privatePages[0]==14 && !list->privatePages[1]);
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
  for (U kind=NATIVE_APX;kind<=NATIVE_APX_IPC;kind++) {
    p=port(kind,-1);
    for (U op=AP_OPEN;op<=AP_UNIT_CLOSE;op++) {
      if (op==AP_YIELD || op==AP_SEND || op==AP_RECEIVE) continue;
      assert(invoke(&p,op,0,NULL)==AP_DENIED);
    }
    assert(invoke(&p,AP_HEAP_INFO,0,NULL)==AP_OK);
    p.caps|=AP_RIGHT_FIND;
    assert(invoke(&p,AP_FIND,0,NULL)==AP_DENIED);
  }
  p=port(NATIVE_APX_CLIENT,-1);
  assert(invoke(&p,AP_UNIT_INFO,0,NULL)==AP_OK);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_SEND,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_CHANNEL_INFO,0,NULL)==AP_DENIED);
  p.signal=1;
  assert(nativeDequeue(&p)==AP_UNIT_EVENT);
  p=port(NATIVE_APX_STATE,-1);
  assert(invoke(&p,AP_STATE_LOAD,0,NULL)==AP_OK);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_SEND,0,NULL)==AP_DENIED);
  assert(invoke(&p,AP_RECEIVE,0,NULL)==AP_DENIED);
  p=port(NATIVE_FINDER,-1);
  assert(invoke(&p,AP_FIND,0,NULL)==AP_OK);
  assert(invoke(&p,AP_OPEN,0,NULL)==AP_DENIED);
  testSurface();
  channelTests();
  documentTests();
  puts("PASS APC1 permissions, stale descriptors, file rollback, input and bounded replies");
}
