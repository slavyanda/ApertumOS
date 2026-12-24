// Feed the real Explorer range code pointer samples and deterministic clock
// ticks. A small in-memory filesystem exercises the actual trash operations.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
enum { COUNT=768, CAP=256, BASE=12288, SECTORS=524288, NOTE, FILES };
static int page,file,pos,total,theme,speed,ru,autoTheme,manualPalette;
static int palette,background,solid,still,mounted,recovered,slot,ioError;
static U generation;
static char files[COUNT][CAP],names[64][20];
static int min(int a,int b) { return a<b ? a : b; }
static int max(int a,int b) { return a>b ? a : b; }
static int clamp(int x,int a,int b) { return min(b,max(x,a)); }
static int length(char *s) { return strlen(s); }
static int eq(char *a,char *b) { return !strcmp(a,b); }
static void copy(char *p,char *s) { strcpy(p,s); }
static int openNoteHere(void) { abort(); }
static void logline(char *s) { (void)s; }
static int probe(void) { return 1; }
static int failWrite;
static int transfer(U at,void *buf,U count,int write) {
  (void)at;
  if (write && failWrite && !--failWrite) return 0;
  if (!write) memset(buf,0,count*512);
  return 1;
}
static U checksum(void *p,U n) { (void)p; (void)n; return 0; }
static int same(void *p,void *q,U n) { return !memcmp(p,q,n); }
static void loadLegacy(void) {
  mounted=total=1;
  copy(names[0],"welcome.txt");
}
enum { APP_END=1 };
static struct { int active, app; void *view; } win[APP_END+2];
static int windowCount = APP_END;
#define APERTUM_DESKTOP
#include "fs.h"

static int active=FILES,held,mx,my,lock,menu,popup,form,pkgView=-1,opened;
static char *notice;
static L ticks;
static int front(void) { return active; }
static int hit(int x,int y,int w,int h) { return mx>=x && mx<x+w && my>=y && my<y+h; }
static void activateEntry(void) { opened++; }

enum { mint, ink, white };
static void box(int x,int y,int w,int h,int color) {
  (void)color;
  assert(x>=0 && y>=52 && w>0 && h>0 && x+w<=570 && y+h<=336);
}
static void glass(int x,int y,int w,int h,int r,int color,int opacity) {
  assert(!r && opacity>0);
  box(x,y,w,h,color);
}
#define APERTUM_VM
#include "file_selection.h"
#include "file_commands.h"

static void folder(int n) {
  memset(&fs,0,sizeof fs);
  loadVolume();
  for (int i=1;i<=n;i++) {
    nodes[i]=(Node){.type=TXT,.parent=INBOX};
    snprintf(nodes[i].name,sizeof nodes[i].name,"file-%d",i);
  }
  enterDir(INBOX);
  assert(items==n);
}
static void press(int row) {
  held=1;
  mx=220;
  my=52+row*36+17;
  filePress(0,0);
}
static void move(int y) {
  mx=385;
  my=y;
  fileMotion(1);
  assert(!fileScrollTick());
}
static void release(void) {
  held=0;
  fileMotion(0);
  ticks+=100;
  assert(!filePressed && !fileScrollTick());
}
static int advance(int n) {
  ticks+=n;
  return fileScrollTick();
}
static void testEdges(void) {
  folder(0);
  press(3);
  assert(!filePressed && !fileCount());
  folder(19);
  press(2);
  release();
  assert(!opened && selection==2);
  press(2); // too slow to count as a double click
  held=0;
  fileMotion(0);
  assert(!opened);
  ticks+=40;
  press(2);
  release();
  assert(opened==1);
  press(2);
  move(332);
  assert(fileCount()==6 && !advance(21));
  assert(advance(1) && fileViewport()==1 && selection==8);
  assert(!advance(9) && advance(1) && fileViewport()==2);
  move(220);
  assert(!advance(500) && fileViewport()==2);
  move(336);
  for (int i=0;i<9;i++) assert(advance(i ? 10 : 22));
  assert(!advance(100) && fileViewport()==11);
  assert(fileFirst()==2 && fileLast()==18 && fileCount()==17);
  drawFileRange(0,0);
  assert(fileCount()==17);
  refreshList();
  assert(filePressed && fileViewport()==11 && fileCount()==17);
  move(54);
  assert(!advance(21) && advance(1) && selection==10);
  for (int i=0;i<10;i++) assert(advance(10));
  assert(!advance(100) && fileFirst()==0 && fileLast()==2);
  drawFileRange(0,0);
  release();
  assert(opened==1 && fileCount()==3);

  // The final viewport is filled even when the last page is partial.
  fileNavigate(18,0);
  assert(fileViewport()==11);
  extendRange(16);
  fileSetFirst(0);
  assert(fileFirst()==16 && fileLast()==18 && fileViewport()==0);
  fileSetFirst(900);
  assert(fileViewport()==11 && fileCount()==3);
  selection=18;
  listDir();
  selection=16;
  press(5);
  release();
  assert(opened==1 && selection==16);
  press(7);
  move(-100);
  while (advance(22)) {}
  release();
  assert(fileCount()==19 && !fileFirst() && fileLast()==18);
  refreshList();
  assert(fileCount()==19);
  assert(recycle(17));
  refreshList();
  assert(items==18 && fileCount()==1);
  press(0);
  move(450);
  assert(advance(22) && fileViewport()==4);
  active=NOTE;
  assert(advance(1) && !filePressed && fileCount()==1);
  active=FILES;
  release();
}

static void testBatch(void) {
  folder(INBOX-1);
  press(0);
  move(500);
  while (advance(22)) {}
  release();
  assert(fileCount()==INBOX-1 && captureBatch(0) && batchCount==INBOX-1);
  assert(applyBatch(0));
  trashView=1;
  selection=0;
  listDir();
  assert(items==INBOX-1);
  press(0);
  move(500);
  while (advance(22)) {}
  release();
  assert(restoreRange());
  listDir();
  assert(!items);
  enterDir(INBOX);
  assert(items==INBOX-1);

  press(2);
  move(335);
  for (int i=0;i<20;i++) assert(advance(22));
  release();
  assert(captureBatch(0) && batchCount==26);
  // A stale confirmation must do nothing, even to the earlier safe rows.
  assert(recycle(28) && !applyBatch(0) && !nodes[3].flags);
  assert(restore(28) && captureBatch(0) && applyBatch(0));
  trashView=1;
  selection=0;
  listDir();
  press(0);
  move(360);
  while (advance(22)) {}
  release();
  assert(captureBatch(1) && batchCount==26 && applyBatch(1));
  assert(nodes[2].type && !nodes[3].type && !nodes[28].type && nodes[29].type);
  enterDir(ROOT);
  press(0);
  move(140);
  release();
  assert(!captureBatch(0) && !batchCount && *notice);
}
static void testRestore(void) {
  folder(4);
  nodes[1].parent=2;
  nodes[2].type=DIR;
  for (int i=1;i<=4;i++) assert(recycle(i));
  trashView=1;
  listDir();
  press(0);
  move(175);
  release();
  assert(restoreRange() && !nodes[1].flags && !nodes[2].flags);
  assert(recycle(3) && recycle(4));
  assert(create(INBOX,nodes[3].name,TXT)>0);
  listDir();
  press(0);
  move(100);
  release();
  assert(!restoreRange() && nodes[3].flags && !nodes[4].flags);
}
static void testEditors(void) {
  folder(4);
  nodes[2].type=DIR;
  nodes[1].parent=2;
  file=1;
  copy(files[file],"яz");
  pos=1;
  noteClampCursor();
  assert(pos==0);
  pos=18;
  noteClampCursor();
  assert(pos==3);

  // Two editors share a file, and a third is browsing the parent folder.
  NoteView other={.file=1,.pos=2}, picker={.file=3,.note={.picking=1,.folder=2}};
  windowCount=APP_END+2;
  win[APP_END]=(__typeof__(*win)){1,NOTE,&other};
  win[APP_END+1]=(__typeof__(*win)){1,NOTE,&picker};
  assert(recycle(2));
  assert(file==0 && !pos && other.file==0 && !other.pos);
  assert(!picker.note.picking && picker.file==3);
  purge(2);
  assert(create(INBOX,"replacement",TXT)==1);
  assert(other.file!=1 && !file);
  windowCount=APP_END;
}
static void testClipboard(void) {
  folder(3);
  fileClipboard.count=0;
  copy(files[1],"Кириллица");
  nodes[2].type=BIN;
  nodes[2].size=4;
  memcpy(files[2],"a\0b!",4);
  nodes[3].type=PKG;
  nodes[3].size=2;
  memcpy(files[3],"AB",2);
  changed[1]=changed[2]=changed[3]=1;
  fileSelectAll();
  assert(fileCount()==3);
  stageFiles(0);
  assert(fileClipboard.count==3);
  pasteFiles();
  assert(idByName(INBOX,"file-1")==1);  // protected destination
  int dst=create(ROOT,"dst",DIR);
  visitFolder(dst,0);
  int conflict=create(dst,"file-3",TXT);
  pasteFiles();
  assert(idByName(dst,"file-1")==-1 && idByName(dst,"file-3")==conflict);
  erase(conflict);
  failWrite=1; // failed flush of earlier, independent writes
  pasteFiles();
  assert(!failWrite && idByName(dst,"file-1")==-1 && idByName(INBOX,"file-3")==3);
  assert(syncVolume());
  // Three file data writes, then index and header. Every interrupted
  // transaction must leave the entire source untouched and be retryable.
  for (int step=1;step<=5;step++) {
    failWrite=step;
    pasteFiles();
    assert(!failWrite && fileClipboard.count==3);
    for (int i=1;i<=3;i++)
      assert(idByName(dst,nodes[i].name)==-1 && idByName(INBOX,nodes[i].name)==i);
    assert(syncVolume());
  }
  pasteFiles();
  assert(items==3);
  int text=idByName(dst,"file-1"), data=idByName(dst,"file-2"), pkg=idByName(dst,"file-3");
  assert(text>3 && eq(files[text],"Кириллица") && idByName(INBOX,"file-1")==1);
  assert(data>3 && nodes[data].size==4 && !memcmp(files[data],files[2],4));
  assert(pkg>3 && nodes[pkg].type==PKG && !memcmp(files[pkg],files[3],2));

  fileSelectAll();
  stageFiles(1);
  assert(fileClipboard.count==3);
  visitFolder(ROOT,0);
  failWrite=1;
  pasteFiles();
  assert(!failWrite && idByName(dst,"file-2")==data && idByName(ROOT,"file-2")==-1);
  pasteFiles();
  assert(idByName(ROOT,"file-2")==data && !fileClipboard.count);
  assert(idByName(dst,"file-1")==-1 && eq(files[text],"Кириллица"));
  stageFiles(1);
  assert(recycle(text));
  purge(text);
  assert(create(ROOT,"different",TXT)==text);
  visitFolder(dst,0);
  pasteFiles();
  assert(!fileClipboard.count && idByName(ROOT,"different")==text);

  visitFolder(ROOT,0);
  selection=0;
  stageFiles(1);
  assert(!fileClipboard.count); // protected welcome
  stageFiles(0);
  assert(fileClipboard.count==1);
  fileSelectAll();
  stageFiles(0);
  assert(!fileClipboard.count); // includes folders
  folder(3);
  fileSelectAll();
  for (int i=0;i<2;i++) {
    nodes[2].type=i ? APP : A4_STREAM;
    stageFiles(0);
    assert(!fileClipboard.count);
    stageFiles(1);
    assert(!fileClipboard.count);
  }
  folder(INBOX-1);
  fileSelectAll();
  stageFiles(0);
  visitFolder(ROOT,0);
  pasteFiles();
  assert(idByName(ROOT,"file-1")==-1);
}

static void testHistory(void) {
  folder(18);
  folderHistory=(FolderHistory){0};
  extendRange(15);
  assert(fileCount()==16 && fileViewport()==8);
  extendRange(3);
  assert(fileCount()==4 && fileViewport()==3);
  visitFolder(ROOT,0);
  visitFolder(ROOT,1);
  assert(trashView);
  traverseFolders(-1);
  assert(cwd==ROOT && !trashView);
  traverseFolders(-1);
  assert(cwd==INBOX);
  traverseFolders(1);
  assert(cwd==ROOT && !trashView);
  int d=create(ROOT,"Project",DIR);
  visitFolder(d,0);
  traverseFolders(1);
  assert(cwd==d && !trashView); // previous Forward path discarded
  visitFolder(INBOX,0);
  assert(recycle(d));
  purge(d);
  assert(create(ROOT,"Reused",DIR)==d);
  traverseFolders(-1);
  assert(cwd==ROOT); // skip the deleted directory
  for (int i=0;i<80;i++) visitFolder(i%2 ? INBOX : ROOT,0);
  assert(folderHistory.count==FILE_HISTORY);
  traverseFolders(-1);
  assert(cwd==ROOT);
}

int main(void) {
  testEdges();
  testBatch();
  testRestore();
  testEditors();
  testClipboard();
  testHistory();
  char path[]="/",*p=path;
  fsCmd("ls",word(&p),"","");
  puts("PASS stationary edge scroll, reverse, partial page, capture, 765 rows, protection, trash, restore, purge, editor references, double click, history, file copy/cut, rollback");
}
