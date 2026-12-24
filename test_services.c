// Exercise the same control path used by the desktop and terminal. Simulated
// hardware counts observable operations instead of accessing DMA and storage.
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { COUNT=4, READY=3, W=1280, dockY=744 };
static L runtimeClock;
static U regs[1024],*nic;
#define REG(n) regs[(n)/4]
static struct {
  U state,kind,secure,peer,port,sport,qid,local;
  B host[128],path[384],expectedHash[32];
} net;
static B tcp[1024],tls[64],chain[32],tlsBuffer[512];
static U polls,cancels,dhcp,slices,saves,fs,lastFs;
typedef U Index;
static int currentUid;
static U reconstructions;
static int cached;
static int sameView(void) { return cached && fs==lastFs; }
static Index *profileImage(void) { reconstructions++; return &fs; }
static int hardware=1,isolated=1,mounted=1,ioFault;
static B changed[COUNT];
static int svcAdmin(void) { return currentUid==0; }
static int userReady(void) { return isolated; }
static void ethernetStop(void) { REG(0x400)=REG(0x100)=0; }
static int ethernetHealthy(void) { return nic && REG(0x400)==2 && REG(0x100)==2; }
static int ethernetInit(void) {
  if (!hardware) return 0;
  nic=regs;
  REG(0x400)=REG(0x100)=2;
  return 1;
}
static void startDhcp(void) { dhcp++; net.state=1; }
static int netPoll(void) { polls++; return 0; }
static void netEnd(char *message) { assert(*message); cancels++; net.state=READY; }
static int schedule(void) { slices++; return 1; }
static int same(void *a,void *b,U n) { return !memcmp(a,b,n); }
static int syncVolume(void) {
  saves++;
  if (ioFault) return 0;
  memset(changed,0,sizeof changed);
  lastFs=fs;
  return 1;
}
static char output[128][64];
static U printed;
static int length(const char *s) { return strlen(s); }
static void copy(char *d,const char *s) { strcpy(d,s); }
static int eq(const char *a,const char *b) { return !strcmp(a,b); }
static int starts(B *p,char *s) { return !strncmp((char *)p,s,strlen(s)); }
static void logline(const char *s) {
  assert(printed<128 && strlen(s)<64);
  copy(output[printed++],s);
}
static char *decimal64(L value) {
  static char tmp[21];
  snprintf(tmp,sizeof tmp,"%llu",value);
  return tmp;
}
static void a4Log(char *s,L value) {
  char row[64];
  snprintf(row,sizeof row,"%s%llu",s,value);
  logline(row);
}
static int popup,menu,mx,my;
static U panel,mint,white,muted,ink;
static int max(int a,int b) { return a>b?a:b; }
static int hit(int x,int y,int w,int h) { return mx>=x && my>=y && mx<x+w && my<y+h; }
#define surface(...) (void)0
#define card(...) (void)0
#define box(...) (void)0
#define button(...) (void)0
#define txt(...) (void)0
static int uiText(int x,int y,U fg,const char *s) {
  (void)y; (void)fg;
  return x+length(s);
}
#define APERTUM_SVC_POLICY
static U svcManual,svcRevision;
static int svcInvalid;
static int svcPersist(U value) {
  assert(!currentUid);
  svcManual=value;
  svcRevision++;
  svcInvalid=0;
  return 1;
}
static void notify(char *s) { (void)s; }
#include "services.h"

static int mock(int phase) { (void)phase; return 0; }
static int openFailure;
static int transient(int phase) { return phase==SVC_OPEN && openFailure ? SVC_ERROR : 0; }
static char trace[64];
static U step;
static int record(char mark,int phase) {
  assert(step<sizeof trace-1);
  trace[step++]=phase==SVC_CLOSE ? mark+'A'-'a' : mark;
  return 0;
}
static int child(int phase) { return record('b',phase); }
static int leaf(int phase) { return record('c',phase); }
static void protocol(void) {
  SvcManager m={0};
  SvcInfo answer;
  SvcPacket msg={{'A','S','C','1'},SVC_START,0,{0,0}};
  assert(!svcRegister(&m,0,"loop",1,1,mock));
  assert(!svcRegister(&m,0,"empty",0,1,NULL));
  assert(!svcRegister(&m,0,"",0,0,mock));
  assert(!svcRegister(&m,0,"sixteenlettersxx",0,0,mock));
  assert(!svcRegister(&m,0,"upperCase",0,0,mock));
  assert(svcRegister(&m,0,"root",0,1,transient));
  assert(!svcRegister(&m,1,"root",1,1,mock));
  assert(!svcRegister(&m,1,"forward",4,1,mock));
  assert(svcRegister(&m,1,"child",1,0,child));
  assert(svcRegister(&m,2,"leaf",2,0,leaf));
  assert(svcDispatch(&m,NULL,8,1,0,&answer)==SVC_BAD_PACKET);
  assert(svcDispatch(&m,&msg,8,1,0,NULL)==SVC_BAD_PACKET);
  assert(svcDispatch(&m,&msg,9,1,0,&answer)==SVC_BAD_PACKET);
  for (U i=0;i<8;i++) assert(svcDispatch(&m,&msg,i,1,0,&answer)==SVC_BAD_PACKET);
  for (U i=0;i<sizeof msg;i++) {
    B *p=(B *)&msg;
    p[i]^=255;
    assert(svcDispatch(&m,&msg,8,1,0,&answer)==(i==5 ? SVC_UNKNOWN : SVC_BAD_PACKET));
    p[i]^=255;
  }
  assert(!m.running && !m.used && !step);
  openFailure=1;
  assert(svcAdvance(&m,0,0));
  assert(m.entries[0].info.state==SVC_BACKOFF && m.entries[0].info.due==100);
  assert(!svcAdvance(&m,99,1));
  assert(svcAdvance(&m,100,1) && m.entries[0].info.due==300);
  assert(m.entries[1].info.state==SVC_WAITING && !m.running && !step);
  openFailure=0;
  assert(svcAdvance(&m,300,1) && m.running==7 && eq(trace,"bc"));
  msg.operation=SVC_RESTART;
  assert(svcDispatch(&m,&msg,8,1,310,&answer)==SVC_OK);
  assert(m.running==7 && eq(trace,"bcCBbc"));
  msg.operation=SVC_STOP;
  assert(svcDispatch(&m,&msg,8,1,315,&answer)==SVC_OK && !m.running);
  for (U i=3;i<SVC_LIMIT;i++) {
    char name[]={'x',(char)('a'+i),0};
    assert(svcRegister(&m,i,name,0,0,mock));
  }
  assert(!svcRegister(&m,SVC_LIMIT,"overflow",0,0,mock));
}

static void controls(void) {
  servicesInit();
  assert(svcNetEnabled() && svcHttpEnabled() && dhcp==1);
  runtimeClock=1;
  assert(serviceTick() && polls==1 && slices==1 && !saves);
  assert(serviceCommand("svc list") && printed==4);
  assert(eq(output[0],"net  running") && eq(output[3],"autosave  running"));
  assert(serviceCommand("svc status http") && eq(output[5],"Requires  net"));
  assert(!serviceCommand("svcx"));
  assert(serviceCommand("svc status") && printed==14);
  assert(serviceCommand("svc stop apps extra") && svcManager.running==15);
  net.state=READY+1;
  net.local=42;
  tcp[12]=tls[0]=chain[3]=tlsBuffer[1]=net.host[127]=net.path[42]=net.expectedHash[0]=1;
  svcSessionReset();
  assert(cancels==1 && net.local==42 && net.state==READY && svcHttpEnabled());
  assert(!tcp[12] && !tls[0] && !chain[3] && !tlsBuffer[1] &&
         !net.host[127] && !net.path[42] && !net.expectedHash[0]);
  net.state=READY+1;
  assert(serviceCommand("svc stop net"));
  assert(!svcNetEnabled() && !svcHttpEnabled() && cancels==2 && !REG(0x400) && !REG(0x100));
  assert(svcManager.entries[SVC_HTTP].info.state==SVC_WAITING);
  runtimeClock=2;
  assert(serviceTick() && polls==1 && slices==2);
  assert(serviceCommand("svc start net") && svcHttpEnabled() && dhcp==2);
  assert(serviceCommand("svc stop http") && svcNetEnabled() && !svcHttpEnabled());
  assert(serviceCommand("svc restart net") && !svcHttpEnabled() && dhcp==3);
  assert(serviceCommand("svc start http") && svcHttpEnabled());
  assert(serviceCommand("svc") && popup==SERVICE_PANEL);
  mx=790; my=401;
  currentUid=1;
  servicePanel(0);
  servicePanel(1);
  assert(svcManager.running==15);
  assert(serviceCommand("svc stop apps") && eq(output[printed-1],"Service control requires administrator rights"));
  SvcInfo p;
  for (U id=0;id<SYSTEM_SERVICES;id++) {
    SvcInfo baseline;
    assert(svcControl(SVC_STATUS,id,&baseline)==SVC_OK);
    for (U op=SVC_START;op<=SVC_RESTART;op++) {
      assert(svcControl(op,id,&p)==SVC_DENIED);
      assert(svcControl(SVC_STATUS,id,&p)==SVC_OK && !memcmp(&p,&baseline,sizeof p));
    }
  }
  assert(cancels==2 && dhcp==3);
  for (U i=0;i<40;i++) {
    runtimeClock=i+3;
    assert(svcControl(1+i%3,SVC_APPS,&p)==SVC_DENIED && svcManager.running==15);
  }
  assert(svcControl(SVC_STATUS,SVC_APPS,&p)==SVC_OK && p.polls==2);
  printed=0;
  assert(serviceCommand("svc log") && printed==SVC_HISTORY);
  assert(eq(output[0],"11  apps denied restart") && eq(output[31],"42  apps denied start"));
  currentUid=0;
  servicePanel(1);
  runtimeClock++;
  assert(!serviceTick() && slices==2 && polls==2);
  servicePanel(1);
  runtimeClock++;
  assert(serviceTick() && slices==3 && polls==3);
  isolated=0;
  runtimeClock++;
  assert(serviceTick() && svcManager.entries[SVC_APPS].info.state==SVC_UNAVAILABLE && slices==3);
}

static void autosave(void) {
  runtimeClock=200;
  serviceTick();
  assert(!saves);
  currentUid=-1;
  fs++;
  runtimeClock=400;
  serviceTick();
  assert(!saves && lastFs!=fs);
  currentUid=1;
  runtimeClock=600;
  serviceTick();
  assert(saves==1 && lastFs==fs);
  U previous=reconstructions;
  cached=1;
  runtimeClock+=200;
  serviceTick();
  assert(reconstructions==previous && saves==1);
  // A dirty data page still needs a save even if the cached index matches.
  changed[3]=1;
  ioFault=1;
  SvcInfo *p=&svcManager.entries[SVC_AUTOSAVE].info;
  for (U attempt=0;attempt<=SVC_RETRIES;attempt++) {
    runtimeClock+=200;
    assert(serviceTick() && p->failures==attempt+1 && changed[3]);
    if (attempt==SVC_RETRIES) break;
    assert(p->state==SVC_BACKOFF && p->due==runtimeClock+(100u<<attempt));
    runtimeClock=p->due-1;
    serviceTick();
    assert(p->state==SVC_BACKOFF);
    runtimeClock++;
    assert(serviceTick() && p->state==SVC_RUNNING && p->streak==attempt+1);
  }
  assert(p->state==SVC_FAILED && saves==7);
  runtimeClock+=10000;
  serviceTick();
  assert(saves==7);
  ioFault=0;
  assert(serviceCommand("svc restart autosave") && p->state==SVC_FAILED);
  currentUid=0;
  assert(serviceCommand("svc restart autosave") && p->state==SVC_RUNNING);
  runtimeClock+=200;
  serviceTick();
  assert(!changed[3] && saves==8);
  mounted=0;
  runtimeClock+=200;
  serviceTick();
  assert(p->state==SVC_UNAVAILABLE && saves==8);
}

static void startup(void) {
  printed=currentUid=0;
  hardware=isolated=mounted=1;
  svcManual=svcRevision=0;
  svcManager=(SvcManager){0};
  servicesInit();
  assert(svcManager.running==15);
  assert(serviceCommand("svc disable net"));
  assert(serviceCommand("svc disable autosave") && svcManual==9);
  assert(serviceCommand("svc policy") && eq(output[3],"net  manual"));
  assert(svcManager.running==15 && svcRevision==2);
  assert(serviceCommand("svc disable net extra") && svcRevision==2);
  assert(serviceCommand("svc enable unknown") && svcRevision==2);
  assert(!svcStartup(SVC_LIMIT,0));
  svcManager=(SvcManager){0};
  servicesInit();
  assert(svcManager.running==4 && !svcNetEnabled() && !svcHttpEnabled());
  assert(svcManager.entries[SVC_HTTP].info.state==SVC_WAITING);
  assert(serviceCommand("svc start net") && svcManager.running==7 && svcManual==9);
  assert(serviceCommand("svc enable net") && svcManual==8);
  currentUid=1;
  assert(serviceCommand("svc disable apps") && svcManual==8);
  assert(serviceCommand("svc enable autosave") && svcManual==8);
  assert(serviceCommand("svc reset confirm") && svcManual==8);
  assert(serviceCommand("svc log") && eq(output[printed-1],"20000  autosave denied enable"));
  mx=465; my=270;
  popup=SERVICE_PANEL;
  servicePanel(1);
  assert(svcManual==8);
  currentUid=0;
  servicePanel(1);
  assert(svcManual==9 && svcManager.running==7);
  svcInvalid=1;
  assert(serviceCommand("svc enable net") && svcManual==9);
  assert(serviceCommand("svc reset confirm") && !svcManual && !svcInvalid);
  svcManager=(SvcManager){0};
  servicesInit();
  assert(svcManager.running==15);
  puts("PASS ASB1 boot order, manual mode, dependencies, panel, access controls and journal");
}
int main(void) {
  (void)panel; (void)mint; (void)ink;
  protocol();
  controls();
  autosave();
  svcSessionReset();
  assert(!net.host[0] && !net.path[0] && !net.peer);
  svcManager=(SvcManager){0};
  hardware=0;
  nic=NULL;
  servicesInit();
  assert(!svcManager.running && svcManager.entries[SVC_HTTP].info.state==SVC_WAITING);
  runtimeClock=20000;
  startup();
  puts("PASS ASC1 packets, dependencies, session cleanup, privileges, scheduling and retries");
  return 0;
}
