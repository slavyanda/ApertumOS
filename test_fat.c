// Memory-backed USB data volume. Give every other cluster to a pre-existing
// file to force the exchange code to follow scattered clusters across FAT pages.
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
#include "block.h"

enum { CAP=131072, COUNT=2, APPS=5, INBOX=6, TXT=1, BIN=2,
       SECTORS=70000, FAT=32, SPAN=550, ROOT_SECTOR=FAT+SPAN*2 };
static B media[SECTORS*512];
static int massIO(void *context,U op,L lba,U count,B *buf) {
  (void)context;
  if (op == BLOCK_FLUSH) return 1;
  assert(lba + count <= SECTORS && count <= 8);
  if (op == BLOCK_WRITE) memcpy(media+lba*512, buf, count*512);
  else memcpy(buf, media+lba*512, count*512);
  return 1;
}
static U dword(B *p) { U v; memcpy(&v,p,4); return v; }
static void put(U offset,U n) { memcpy(media+offset,&n,4); }

// Minimal shell and local file slots. All USB and FAT operations are real.
static int mounted=1, cwd=0;
static struct { int type; U size; } nodes[COUNT];
static char files[COUNT][CAP], result[128];
static void logline(char *s) { assert(strlen(s)<sizeof result); strcpy(result,s); }
static int eq(char *a,char *b) { return !strcmp(a,b); }
static int starts(B *a,char *b) { return !strncmp((char *)a,b,strlen(b)); }
static U length(char *s) { return strlen(s); }
static int resolve(char *path) { return eq(path,"demo.bin") ? 0 : -1; }
static int directory(int id) { return id==cwd; }
static int create(int dir,char *path,int type) {
  assert(dir==cwd && eq(path,"demo.bin"));
  if (nodes[1].type) return -1;
  nodes[1].type=type;
  return 1;
}
static void listDir(void) {}
static int syncVolume(void) { return 1; }
#include "fat_exchange.h"

static void fixture(void) {
  media[12]=2; media[13]=1; media[14]=FAT; media[16]=2;
  put(32,SECTORS);
  put(36,SPAN);
  put(44,2);
  media[48]=1; media[50]=6;
  memcpy(media+82,"FAT32   ",8);
  media[510]=85; media[511]=170;
  for (U i=512; i<=7*512; i+=6*512) {
    put(i,0x41615252);
    put(i+484,0x61417272);
    put(i+508,0xaa550000);
  }
  put(FAT*512,FAT_EOC);
  put(FAT*512+4,FAT_MASK);
  put(FAT*512+8,FAT_MASK);
  for (U c=4; c<520; c+=2) {
    put(FAT*512+4*c,FAT_MASK);
    memset(media+(ROOT_SECTOR+c-2)*512,0x55,512);
  }
  memcpy(media+(FAT+SPAN)*512,media+FAT*512,SPAN*512);
  nodes[0].size=CAP-1;
  nodes[0].type=BIN;
  for (U i=0; i<CAP-1; i++) files[0][i]=(char)(i*13);
}

int main(void) {
  fixture();
  Drive *d=driveAdd("USB",0,massIO,SECTORS,8);
  assert(d && !ambiguousVolume);
  B name[11];
  assert(fatName("a1234567.txt",name) && !memcmp(name,"A1234567TXT",11));
  assert(!fatName("../a",name) && !fatName(".a",name) && !fatName("a.",name));
  assert(!fatName("abcdefghx.o",name) && !fatName("a.long",name));
  FatDisk v;
  assert(fatOpen(&v,d));
  media[12]=16;
  assert(!fatOpen(&v,d));
  media[12]=2;
  media[(FAT+SPAN)*512+8]^=1;
  usbFiles("usb put demo.bin");
  assert(!d->writes);
  media[(FAT+SPAN)*512+8]^=1;
  media[7*512]=0;
  usbFiles("usb put demo.bin");
  assert(!d->writes);
  media[7*512]=0x52;
  usbFiles("usb put demo.bin");
  assert(eq(result,"Exported") && d->flushes);
  U writes=d->writes;
  assert(!memcmp(media+(FAT+SPAN)*512,media+FAT*512,SPAN*512));
  for (U c=4; c<520; c+=2) {
    assert(dword(media+FAT*512+4*c)==FAT_MASK);
    for (U j=0; j<512; j++) assert(media[(ROOT_SECTOR+c-2)*512+j]==0x55);
  }
  usbFiles("usb put demo.bin");
  assert(eq(result,"USB file already exists") && d->writes==writes);
  usbFiles("usb ls");
  assert(eq(result,"DEMO.BIN"));
  usbFiles("usb get demo.bin");
  assert(eq(result,"Imported") && nodes[1].type==BIN && nodes[1].size==CAP-1);
  assert(!memcmp(files[0],files[1],CAP-1) && d->writes==writes);
  put(FAT*512+12,3);
  put((FAT+SPAN)*512+12,3); // self-referencing chain
  usbFiles("usb get demo.bin");
  assert(eq(result,"USB read failed or file too large") && d->writes==writes);
  driveRemove(d);
  puts("PASS FAT32 maximum size, fragmentation, mirrors, bad chain and duplicate protection");
}
