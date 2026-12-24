// Exercise the actual formatter, mount and commit code with simulated power
// loss. Map just the front and back of a >2 TiB disk into host RAM.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { COUNT=768, CAP=131072, NOTE=0 };
static char files[COUNT][CAP], names[64][20], result[256];
static int total,file,page,theme,speed,ru,pos,palette,background,solid,still;
static int length(char *s) { return (int)strlen(s); }
static void copy(char *p,char *s) { strcpy(p,s); }
static int eq(char *a,char *b) { return !strcmp(a,b); }
static void logline(char *s) { strcpy(result,s); }
static int max(int a,int b) { return a>b ? a : b; }
static int clamp(int x,int a,int b) { return x>b ? b : max(x,a); }
static void openapp(int id) { (void)id; abort(); }
static B in(U port) { (void)port; abort(); }
static void out(U port,U v) { (void)port; (void)v; abort(); }
static U dword(B *p) { U v; memcpy(&v,p,4); return v; }
static L qword(B *p) { L v; memcpy(&v,p,8); return v; }
#define APERTUM_AFS4
#define APERTUM_USER_MODE
#include "block.h"
#ifdef APERTUM_ASYNC
static L ticks;
static void (*worker)(void *);
static void *task;
static int parallel=1,delayed,failFlush;
static int streamCanOffload(Drive *d) { assert(d==systemDrive); return parallel; }
// Defer execution to the second poll, like a device with non-zero latency.
static U smpSubmit(void (*fn)(void *),void *context) {
  assert(!worker);
  worker=fn; task=context; delayed=1;
  return 1;
}
static void smpJoin(U id) {
  assert(id==1 && worker);
  worker(task);
  worker=NULL;
}
static int smpCollect(U id) {
  if (delayed) { delayed=0; return 0; }
  smpJoin(id);
  return 1;
}
#endif
#include "volume.h"
#include "fs.h"
enum { SSD_BYTES=5013 };
const B payload[SSD_BYTES]={'M','Z',[SSD_BYTES-1]=0x55};
#include "ssd_format.h"

static const L sectors=(1ULL<<32)+1234567;
enum { TAIL=32768, FRONT=A4_START };
static B front[FRONT*512], tail[TAIL*512];
static U failWrite, writes;
static L corruptRead;
static B *address(L at,U n) {
  if (at<FRONT && at+n<=FRONT) return front+at*512;
  assert(at>=sectors-TAIL && at+n<=sectors);
  return tail+(at-(sectors-TAIL))*512;
}
static int fake(void *ctx,U op,L at,U n,B *data) {
  (void)ctx;
#ifdef APERTUM_ASYNC
  if (op==BLOCK_FLUSH && failFlush) return 0;
#endif
  if (op==BLOCK_FLUSH) return 1;
  B *p=address(at,n);
  if (op==BLOCK_READ) {
    memcpy(data,p,n*512);
    if (at==corruptRead) data[0]^=1;
  } else {
    if (++writes==failWrite) return 0;
    memcpy(p,data,n*512);
  }
  return 1;
}
static void restart(Drive *d) {
  d->failed=mounted=ioError=recovered=afs4=0;
  generation=0;
  systemDrive=0;
  memset(changed,0,COUNT);
  memset(&fs,0,sizeof fs);
  memset(&lastFs,0,sizeof lastFs);
  memset(a4Now,0,sizeof a4Now);
  memset(a4Last,0,sizeof a4Last);
  assert(chooseVolume() && d==systemDrive);
  loadVolume();
}
static void change(char *s) {
  strcpy(files[0],s);
  changed[0]=1;
}
#ifdef APERTUM_ASYNC
static void complete(void);
#else
static void complete(void) {}
#endif
static void profilesTest(Drive *d) {
  assert(ssdFormat(d,201));
  restart(d);
  assert(mounted && afs4 && !profiled());
  change("admin note");
  fsCmd("mkdir","private","","");
  int folder=resolve("private");
  assert(folder>0);
  fsCmd("write",(char[]){"private/memo"},"admin","");
  assert(syncVolume());
  fs.profiles.tag=PROFILE_TAG;
  strcpy(fs.profiles.user[0].name,"alice");
  assert(syncVolume());
  for (int u=1;u<4;u++) {
    int i=1;
    while (i<INBOX && (nodes[i].type || privateSlot(i))) ++i;
    assert(i<INBOX);
    fs.profiles.home[u-1]=(Home){.note=i};
    strcpy(fs.profiles.user[u].name,u==1 ? "bob" : u==2 ? "chris" : "dave");
    assert(syncVolume());
    assert(!nodes[i].type && privateSlot(i));
  }
  assert(profileValid(&lastFs));
  for (int u=1;u<=3;u++) {
    assert(selectProfile(u));
    assert(!files[0][0] && resolve("private")==-1 && !files[folder][0]);
    assert(!nodes[folder].type && privateSlot(folder));
    assert(create(ROOT,"stream",A4_STREAM)==-1);
    change("my personal note");
    files[0][0]='0'+u;
    fsCmd("mkdir","private","","");
    assert(resolve("private")!=folder);
    fsCmd("write",(char[]){"private/memo"},"guest","");
    assert(syncVolume());
    int memo=resolve("private/memo");
    assert(memo>0 && ownerOf(&lastFs.profiles,memo)==(U)u);
    assert(recycle(memo) && syncVolume());
    assert(restore(memo) && syncVolume());
    fsCmd("verify","welcome.txt","","");
    assert(!strcmp(result,"CRC OK"));
    assert(a4Now[physicalSlot(0)].first!=a4Now[0].first);
    U before=generation;
    assert(syncVolume() && generation==before);
    for (U fault=1;fault<=4;fault++) {
      writes=0; failWrite=fault;
      change("torn write");
      assert(!syncVolume() && ioError);
      failWrite=0;
      restart(d);
      assert(mounted && generation==before && selectProfile(u));
      assert(files[0][0]=='0'+u && !strcmp(files[memo],"guest"));
    }
    assert(selectProfile(0));
    assert(!strcmp(files[0],"admin note") && !strcmp(files[resolve("private/memo")],"admin"));
    assert(!files[memo][0] && privateSlot(memo));
  }
  testFs=lastFs;
  setOwner(&testFs.profiles,folder,2);
  assert(!profileValid(&testFs)); // cross-account parent
  testFs=lastFs;
  testFs.profiles.home[1].note=testFs.profiles.home[0].note;
  assert(!profileValid(&testFs));
  testFs=lastFs;
  memcpy(testFs.profiles.user[3].name,"abcdefghijklmnop",16);
  assert(!profileValid(&testFs));
  testFs=lastFs;
  strcpy(testFs.profiles.user[3].name,"alice");
  assert(!profileValid(&testFs));
  assert(selectProfile(1));
  assert(!selectProfile(4));
  int inserted=0;
  while (profileSpace()) {
    char name[16];
    sprintf(name,"test%d",inserted++);
    assert(create(ROOT,name,DIR)>0);
  }
  assert(inserted==PROFILE_LIMIT-3 && create(ROOT,"full",DIR)<0 && syncVolume());
  assert(selectProfile(0) && create(ROOT,"space",DIR)>0);
  puts("PASS four profiles, private roots, quotas, 12 torn writes and cross-user metadata");
  assert(syncVolume());
  U base=generation;
  for (U fault=1;fault<=4;fault++) {
    writes=0; failWrite=fault;
    fs.profiles.tag=PROFILE_WIDE;
    assert(!syncVolume() && ioError && writes==fault);
    failWrite=0;
    restart(d);
    assert(mounted && generation==base && fs.profiles.tag==PROFILE_TAG && selectProfile(0));
  }
  fs.profiles.tag=PROFILE_WIDE;
  assert(syncVolume() && fs.identities.tag==PROFILE_WIDE && profileCapacity(&fs.profiles)==32);
  for (int u=4;u<PROFILE_COUNT;u++) {
    int i=1;
    while (i<INBOX && (nodes[i].type || privateSlot(i))) ++i;
    assert(i<INBOX);
    fs.profiles.home[u-1]=(Home){.note=i};
    sprintf(fs.profiles.user[u].name,"user_%02d",u);
    assert(syncVolume());
  }
  assert(!selectProfile(32) && selectProfile(31));
  assert(resolve("private")==-1);
  change("owner 31");
  fsCmd("write","memo","highuid","");
  int memo=resolve("memo");
  assert(memo>0 && syncVolume());
  assert(selectProfile(4) && files[0][0]==0 && privateSlot(memo) && resolve("memo")==-1);
  assert(selectProfile(0));
  fs.profiles.quota[31]=2;
  fs.profiles.disabled[31]=1;
  assert(syncVolume());
  restart(d);
  assert(!selectProfile(31) && selectProfile(0));
  testFs=lastFs;
  testFs.profiles.quota[31]=1;
  assert(!profileValid(&testFs));
  testFs=lastFs;
  testFs.profiles.disabled[0]=1;
  assert(!profileValid(&testFs));
  testFs=lastFs;
  testFs.profiles.owner[memo]=255;
  assert(!profileValid(&testFs));
  testFs=lastFs;
  testFs.profiles.reserved[0]=1;
  assert(!profileValid(&testFs));
  fs.profiles.disabled[31]=0;
  assert(syncVolume() && selectProfile(31));
  assert(!strcmp(files[0],"owner 31") && !strcmp(files[memo],"highuid"));
  assert(!profileSpace() && create(ROOT,"excess",DIR)<0);
  U latest=generation;
  address(A4_BASE+A4_META+A4_STRIDE*slot+PROFILE_EXTRA+6,1)[30]^=1;
  restart(d);
  assert(recovered && generation==latest-1 && !selectProfile(31) && selectProfile(0));
  assert(!strcmp(files[0],"admin note") && selectProfile(3) && files[0][0]=='3');
  puts("PASS AID2, 32 profiles, access, limits, 4 interrupted migrations and CRC fallback");
  assert(selectProfile(30) && !a4StreamAllowed(CAP));
  fsCmd("mkfile","blocked","1","t");
  complete();
  assert(resolve("blocked")==-1);
  assert(selectProfile(0));
  fs.profiles.streamMiB[30]=2;
  assert(syncVolume() && selectProfile(30));
  assert(a4StreamAllowed(2<<20) && !a4StreamAllowed((2<<20)+1));
  assert(!a4StreamAllowed(~0ULL));
  fsCmd("mkfile","data","1","t");
  complete();
  int id=resolve("data");
  assert(id>0 && a4StreamUsed(30)==1<<20 && ownerOf(&lastFs.profiles,id)==30);
  fsCmd("cp","data","other","");
  complete();
  int second=resolve("other");
  assert(second>0 && a4StreamUsed(30)==2<<20 && !a4StreamAllowed(CAP));
  assert(a4Last[id].first!=a4Last[second].first);
  assert(a4Stream(id,-1,1<<20,0));
  assert(recycle(second) && syncVolume() && !a4StreamAllowed(CAP));
  fsCmd("mkfile","over","1","z");
  complete();
  assert(resolve("over")==-1);
  assert(selectProfile(0) && privateSlot(id) && resolve("data")==-1);
  testFs=lastFs;
  testFs.profiles.streamMiB[30]=1;
  assert(!a4ProfileValid(&testFs,a4Last));
  assert(selectProfile(30));
  purge(second);
  assert(syncVolume() && a4StreamUsed(30)==1<<20 && a4StreamAllowed(1<<20));
  restart(d);
  assert(selectProfile(30) && resolve("data")==id && a4Stream(id,-1,1<<20,0));
  assert(selectProfile(4) && !a4StreamAllowed(1<<20) && privateSlot(id));
  puts("PASS AID2 stream quota, high UID, copy, trash, release, private data and cold boot");
}
#ifdef APERTUM_ASYNC
static void complete(void) {
  for (int j=0;j<500 && streamActive();j++) {
    ticks++;
    streamTick();
  }
  assert(!streamActive() && !worker && !streamPending && !streamTicket);
  assert(!a4Pinned[0].bytes && !a4Pinned[1].bytes);
}
static void asyncTest(Drive *d) {
  enum { MiB=1<<20 };
  assert(ssdFormat(d,100));
  restart(d);
  assert(!streamStart(-1,ROOT,"bad",0,'x'));
  currentUid=1;
  assert(!streamStart(-1,ROOT,"bad",MiB,'x'));
  currentUid=0;
  U old=generation;
  assert(streamStart(-1,ROOT,"first",MiB*2,'f'));
  assert(!streamStart(-1,ROOT,"conflict",MiB,'b'));
  streamTick();
  assert(worker && !stream.done && streamActive() && resolve("first")<0);
  A4Range pin=a4Pinned[1],other;
  assert(pin.bytes==MiB*2 && a4Find(-1,MiB,&other));
  assert(other.first+a4Blocks(other.bytes)<=pin.first);
  // An unrelated commit retires the pending controller request first.
  change("typed during a write");
  assert(syncVolume() && !worker && stream.done && generation==old+1);
  assert(a4Now[0].first<pin.first);
  streamInfo();
  streamCancel();
  assert(!streamActive() && stream.state==STREAM_CANCELLED && resolve("first")<0);
  restart(d);
  assert(resolve("first")<0 && !strcmp(files[0],"typed during a write"));
  assert(streamStart(-1,ROOT,"first",MiB*2,'f'));
  U flush=d->flushes;
  complete();
  int i=resolve("first");
  assert(i>0 && stream.state==STREAM_OK && stream.done==MiB*2 && stream.submitted==4);
  // Only the last part flushes data. The remaining three flushes are
  // allocation map, nodes and commit header.
  assert(d->flushes-flush==4);
  fsCmd("verify","first","","");
  complete();
  assert(stream.state==STREAM_OK && !strcmp(result,"CRC OK"));
  assert(streamStart(i,ROOT,"second",MiB*2,0));
  streamTick();
  streamCancel();
  assert(!worker && resolve("second")<0);
  parallel=0;
  assert(streamStart(i,ROOT,"second",MiB*2,0));
  complete();
  assert(stream.submitted==0 && stream.state==STREAM_OK);
  int j=resolve("second");
  assert(j>0 && a4Now[j].first!=a4Now[i].first);
  assert(!memcmp(address(a4Now[i].first,1),address(a4Now[j].first,1),MiB*2));
  parallel=1;
  assert(streamStart(i,ROOT,"taken",MiB*2,0));
  streamTick();
  int taken=create(ROOT,"taken",TXT);
  assert(taken>0 && syncVolume());
  complete();
  assert(stream.state==STREAM_FAILED && resolve("taken")==taken && nodes[taken].type==TXT);
  assert(streamStart(j,ROOT,"lost",MiB*2,0));
  streamTick();
  assert(recycle(j));
  purge(j);
  assert(syncVolume());
  complete();
  assert(stream.state==STREAM_FAILED && resolve("lost")<0);
  assert(streamStart(i,ROOT,"logout",MiB*2,0));
  streamTick();
  streamForget();
  assert(!streamActive() && !worker && !stream.name[0] && !streamBuffer[1]);
  assert(streamStart(-1,ROOT,"late",MiB,'k'));
  streamTick();
  failFlush=1;
  complete();
  assert(stream.state==STREAM_FAILED && d->failed && resolve("late")<0);
  failFlush=0;
  restart(d);
  assert(resolve("late")<0 && resolve("first")>0 && resolve("second")<0);
  assert(streamStart(-1,ROOT,"torn",MiB,'p'));
  failWrite=writes+3; // Two data chunks then failure writing metadata.
  complete();
  assert(stream.state==STREAM_FAILED && resolve("torn")<0);
  failWrite=0;
  restart(d);
  assert(resolve("torn")<0 && resolve("first")>0);
  streamForget();
  puts("PASS asynchronous AFS4, pins, interleaved commit, cancellation, stale nodes, flush and torn publish");
}
#endif
#if defined(APERTUM_APS_TEST) || defined(APERTUM_APX_TEST)
#include "test_aps_driver.h"
#elif defined(APERTUM_APU_TEST)
#include "test_apu_driver.h"
#elif defined(APERTUM_FLOW_TEST)
#include "test_flow_driver.h"
#endif
int main(void) {
  Drive *d=driveAdd("test",0,fake,sectors,2048);
  assert(!ambiguousVolume);
  corruptRead=ESP_START+SSD_DATA+3;
  assert(!ssdFormat(d,100) && !dword(front+512));
  corruptRead=~0ULL;
  memset(front,0x55,sizeof front);
  memset(tail,0x55,sizeof tail);
  assert(ssdClearLayout(d));
  assert(!front[0] && !front[sizeof front-1] && !tail[sizeof tail-1]);
  assert(tail[0]==0x55);
  assert(ssdFormat(d,200));
  assert(dword(front+458)==0xffffffff && !memcmp(front+512,"EFI PART",8));
  assert(!memcmp(address(ESP_START+SSD_DATA+3,SSD_CODE),payload,SSD_BYTES));
  assert(!memcmp(front+1024,address(sectors-33,32),16384));
  assert(!memcmp(address(ESP_START+32,SSD_FAT),address(ESP_START+32+SSD_FAT,SSD_FAT),SSD_FAT*512));
  restart(d);
  assert(mounted && afs4 && generation==2 && !recovered);
  assert(a4Now[0].first>0xffffffffu);
#if defined(APERTUM_APS_TEST) || defined(APERTUM_APX_TEST)
  return testAps(d);
#elif defined(APERTUM_APU_TEST)
  return testApu(d);
#elif defined(APERTUM_FLOW_TEST)
  return testFlow(d);
#endif
  a4Space();
  assert(!a4Reserve(1,~0ULL));
  assert(a4Reserve(1,1ULL<<34) && a4Now[1].bytes==(1ULL<<34));
  assert(a4Reserve(1,0));
  A4Range good=a4Now[0];
  a4Now[0].first=~7ULL;
  assert(!a4Valid(nodes,a4Now,sectors));
  a4Now[0]=good;
  nodes[4]=nodes[0];
  a4Now[4]=good;
  assert(!a4Valid(nodes,a4Now,sectors));
  erase(4);
  change("old");
  assert(syncVolume());
  // One write each for data, map, inode array and generation header.
  for (U fault=1;fault<=4;fault++) {
    writes=0; failWrite=fault;
    change("new");
    assert(!syncVolume() && ioError && writes==fault);
    failWrite=0;
    restart(d);
    assert(mounted && generation==3 && !strcmp(files[0],"old"));
  }
  change("new");
  assert(syncVolume());
  restart(d);
  assert(mounted && generation==4 && !strcmp(files[0],"new"));
  address(a4Now[0].first,1)[0]^=1;
  restart(d);
  assert(mounted && generation==3 && recovered && !strcmp(files[0],"old"));
  fsCmd("mkfile","huge","9999999999999999","");
  assert(resolve("huge")==-1);
  char command[]="one 1 z", *s=command, *name=word(&s), *amount=word(&s);
  fsCmd("mkfile",name,amount,s);
#ifdef APERTUM_ASYNC
  complete();
#endif
  fsCmd("cp","one","two","");
#ifdef APERTUM_ASYNC
  complete();
#endif
  int i=resolve("one"), j=resolve("two");
  assert(i>0 && j>0 && a4Now[i].first!=a4Now[j].first);
  assert(a4Stream(j,-1,a4Now[j].bytes,0));
  address(a4Now[j].first,1)[2]^=1;
  assert(!a4Stream(j,-1,a4Now[j].bytes,0));
  fsCmd("cp","two","bad","");
#ifdef APERTUM_ASYNC
  complete();
#endif
  assert(resolve("bad")==-1);
  assert(recycle(j) && syncVolume() && restore(j) && syncVolume());
  L unused=a4Now[j].first;
  assert(recycle(j));
  purge(j);
  assert(syncVolume() && a4Reserve(j,1<<20) && a4Now[j].first==unused);
  for (int k=0;k<2;k++) memset(address(A4_BASE+A4_META+A4_STRIDE*k,1),0,512);
  U before=d->writes;
  restart(d);
  assert(!mounted && ioError && !syncVolume() && before==d->writes);
  address(A4_BASE,1)[47]^=1;
  assert(!apertureVolume(d));
#ifdef APERTUM_ASYNC
  asyncTest(d);
#endif
  profilesTest(d);
  driveRemove(d);
  puts("PASS AFS4 format/readback, 64-bit LBA, overlap, torn commits, fallback, stream CRC and reuse");
}
