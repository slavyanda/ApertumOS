// QEMU-only EFI test. Built in a temporary directory by native_test.py.
// Run exactly the Native allocator, mappings, IDT, and A1 path after handoff.
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
int _fltused;
void *memset(void *p, int v, L n) {
  B *b = p;
  while (n--) *b++ = v;
  return p;
}
void *memcpy(void *p, const void *q, L n) {
  B *b = p;
  const B *a = q;
  while (n--) *b++ = *a++;
  return p;
}
static inline void out(U port, B v) {
  asm volatile("outb %0,%w1" ::"a"(v), "Nd"(port));
}
// Stand in for a framebuffer outside guest RAM. Never dereferenced.
static U *video = (void *)0x60000000000ULL, pitch = 1, H = 1;
#include "pages.h"
#include "paging.h"
#include "timer.h"
#include "user_mode.h"

static void report(const char *s) {
  while (*s) out(0xe9, *s++);
}
static void number(U n) {
  if (n > 9) number(n / 10);
  out(0xe9, '0' + n % 10);
}
__attribute__((noreturn)) static void finish(U line) {
  if (line) {
    report("FAIL line "); number(line);
    report(" self-test "); number(userTestError);
    report(" trap "); number(userTestTrap);
    report(" error "); number(userFaultBits);
  }
  report("\n");
  out(0x501, line ? 0x11 : 0x10);
  for (;;) asm volatile("cli\n hlt");
}
#define CHECK(test) do { if (!(test)) finish(__LINE__); } while (0)

#include "native_space.h"
#include "webtext.h"
#include "native_web.h"
NATIVE_EMBED(probe);
static B webSource[WEB_LIMIT];
static char webResult[WEB_TEXT_CAP],expected[WEB_TEXT_CAP];
static void testWeb(void) {
  static const B page[]="<h1>Заголовок</h1><p>Text &amp; text</p><script>hidden</script>";
  U before=frameFree;
  CHECK(!nativeWeb(webResult,page,WEB_LIMIT+1,1));
  CHECK(nativeWeb(webResult,page,sizeof page-1,1));
  webExtract(expected,page,sizeof page-1,1,0);
  for (U i=0;i<WEB_TEXT_CAP;++i) CHECK(webResult[i]==expected[i]);
  for (U i=0;i<WEB_LIMIT;++i) webSource[i]=i%256;
  for (int html=0;html<2;++html) {
    webExtract(expected,webSource,WEB_LIMIT,html,0);
    CHECK(nativeWeb(webResult,webSource,WEB_LIMIT,html));
    for (U i=0;i<WEB_TEXT_CAP;++i) {
      CHECK(webResult[i]==expected[i]);
      if (!expected[i]) break;
    }
  }
  CHECK(before==frameFree && memoryCheck());
}

static void testTasks(void) {
  NativeImage image={probeProgram,(L)probeEnd-(L)probeProgram};
  NativeTask a={0},b={0};
  U before=frameFree;
  CHECK(!nativeStart(&a,(NativeImage){probeProgram,12}));
  CHECK(!nativeStart(&a,(NativeImage){probeProgram,image.size-1}));
  CHECK(nativeStart(&a,image) && nativeStart(&b,image));
  CHECK(!nativeStart(&a,image));
  ((U *)a.space->package)[0]=5;
  ((U *)b.space->package)[0]=2;
  U *qa=(U *)a.space->data, *qb=(U *)b.space->data;
  CHECK(nativeResume(&a,10)==NATIVE_CALL && qa[0]=='f');
  CHECK(nativeResume(&b,10)==NATIVE_CALL && qb[0]=='c');
  CHECK(!qa[7] && qa[8]==0x1f80 && qa[9]==0x37f);
  CHECK(!qb[7] && qb[8]==0x1f80 && qb[9]==0x37f);
  qa[1]=1; qa[2]=17;
  qb[1]=0; qb[2]=99;
  // Keep the first process spinning until one PIT time slice expires
  // and let the other task finish while this one is still suspended.
  int trap=nativeResume(&a,1);
  CHECK(trap==NATIVE_QUANTUM);
  qa[1]=0;
  CHECK(nativeResume(&b,10)==NATIVE_CALL && qb[0]==101);
  CHECK(qb[4]==0x5a000002 && qb[5]==0x5f80 && qb[6]==qb[4] && qb[10]==5);
  CHECK(nativeResume(&b,10)==0);
  for (int i=0;i<200 && trap==NATIVE_QUANTUM;i++) trap=nativeResume(&a,5);
  CHECK(trap==NATIVE_CALL && qa[0]==22 && a.calls==2 && a.preemptions);
  CHECK(qa[4]==0x5a000005 && qa[5]==0x3f80 && qa[6]==qa[4] && qa[10]==11);
  CHECK(*(U *)userBacking(a.space,UV_RAM)==22 && *(U *)userBacking(b.space,UV_RAM)==101);
  CHECK(nativeResume(&a,10)==0 && !nativeActive && !userSavedStack);
  nativeDrop(&a);
  nativeDrop(&b);
  for (U error=1;error<=6;error++) {
    CHECK(nativeStart(&a,image));
    qa=(U *)a.space->data;
    CHECK(!qa[0] && !userBacking(a.space,UV_RAM));
    CHECK(nativeResume(&a,10)==NATIVE_CALL);
    CHECK(!qa[7] && qa[8]==0x1f80 && qa[9]==0x37f);
    qa[3]=error;
    CHECK(nativeResume(&a,10)==NATIVE_CALL);
    trap=nativeResume(&a,10);
    report("fault "); number(error); report(" vector "); number(trap); report(" pending "); number(a.pendingFp); report("\n");
    if (error==4) {
      CHECK(trap==USER_DENIED && a.calls==2);
    } else CHECK(trap==(error==1?6:error==5?19:error==6?16:14));
    CHECK(!nativeActive && !userSavedStack);
    nativeDrop(&a);
  }
  CHECK(frameFree==before && memoryCheck());
}


#include "search_worker.h"

static void testSearchWorker(void) {
  U before=frameFree;
  SearchWorker w={0};
  CHECK(searchStart(&w,0x10000000) && w.pid==0x10000000 && w.task.calls==1);
  CHECK(!searchStart(&w,123));
  memset(webSource,'a',APD_INPUT);
  webSource[APD_INPUT-1]='b';
  ApdQuery sent={.method=APD_SCAN,.pid=103,.uid=1,.bytes=APD_INPUT,
                 .termBytes=6,.term="aaaaab"};
  CHECK(searchTransaction(&w,&sent,webSource) && sent.result==APD_TEXT &&
        sent.offset==APD_INPUT-6);
  for (U j=0;j<APD_INPUT;j++) CHECK(!w.task.space->package[j]);
  for (U j=0;j<PAGE_BYTES;j++) CHECK(!w.task.space->data[j]);
  ApdQuery copy=sent;
  copy.method|=APD_REPLY;
  CHECK(searchResponse(&copy,&sent));
  copy.offset++;
  CHECK(!searchResponse(&copy,&sent));
  copy.offset--;
  copy.uid=0;
  CHECK(!searchResponse(&copy,&sent));
  copy.uid=1;
  copy.request++;
  CHECK(!searchResponse(&copy,&sent));
  for (U j=0;j<512;j++) {
    ApdQuery q={.method=APD_SCAN,.pid=102,.uid=2,.name="File.txt",.nameBytes=8,
                .term="file",.termBytes=4};
    CHECK(searchTransaction(&w,&q,0) && q.result==APD_NAME && !q.offset);
  }
  CHECK(w.task.calls==514 && w.request==514);
  ApdQuery invalid={.method=~0u};
  CHECK(!searchTransaction(&w,&invalid,0));
  searchStop(&w);
  CHECK(before==frameFree && !w.pid && !w.task.space);
  CHECK(searchStart(&w,0x10000001) && w.request==1 && w.task.calls==1);
  searchStop(&w);
  CHECK(before==frameFree && memoryCheck());
  report("PASS isolated search daemon, 514 exchanges, reset, invalid response and restart\n");
}

static void kernel(void) {
  timer_init();
  userInit();
  if (!nxBit) {
    CHECK(!userSelfTest());
    NativeTask task={0};
    CHECK(!nativeStart(&task,(NativeImage){probeProgram,(L)probeEnd-(L)probeProgram}));
    report("PASS NX unavailable, Native disabled");
    finish(0);
  }
  CHECK(userSelfTest());
  testTasks();
  report("PASS private x87, SSE2, MXCSR, trap or pending exception, reset\n");
  testWeb();
  testSearchWorker();
  CHECK(userSelfTest());
  report("PASS Native CPL3, preemption, resume, syscalls, fault isolation, teardown, web worker");
  finish(0);
}

typedef L (*Fn)(void *, ...);
static B map[512*1024] __attribute__((aligned(8)));
L boot(void *image, void *table) {
  Fn *bs = *(Fn **)((B *)table + 96);
  for (int i = 0; i < 4; i++) {
    L len = sizeof map, key, step;
    U ver;
    CHECK(!bs[7](&len, map, &key, &step, &ver));
    if (!bs[29](image, key)) {
      asm volatile("cli");
      CHECK(memoryInit(map, len, step));
      enterKernel((L)kernelRoot, stackBase + (STACK_PAGES+1)*PAGE_BYTES,
                  &gdtr, kernel);
    }
  }
  finish(__LINE__);
}
