#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int U;
typedef unsigned char B;
#include "kernel_image.h"
static B pe[4096];
enum { BASE=128, SECTIONS=BASE+24+240 };
static void put(U offset,U value) {
  memcpy(pe+offset,&value,4);
}
static U seen;
static int protect(void *context,U at,U n,int w,int x) {
  assert(context==pe && seen<=4 && at==seen*4096);
  assert(n==(seen==0?4096:seen*700));
  assert(w==(seen==3) && x==(seen==1 || seen==4));
  ++seen;
  return 1;
}
static void bad(U offset,U value) {
  U old=imageLong(pe+offset);
  put(offset,value);
  seen=0;
  assert(!imagePermissions(pe,protect,pe) && !seen);
  put(offset,old);
}
static int fail(void *ctx,U at,U n,int w,int x) {
  return protect(ctx,at,n,w,x) && seen!=2;
}
int main(void) {
  put(0,0x5a4d);
  put(60,BASE);
  put(BASE,0x4550);
  put(BASE+4,0x48664);
  put(BASE+20,240);
  put(BASE+24,0x20b);
  put(BASE+56,4096);
  put(BASE+80,20480);
  put(BASE+84,1024);
  for (U j=1;j<=4;j++) {
    U sec=SECTIONS+40*(j-1);
    put(sec+8,700*j);
    put(sec+12,j*4096);
    put(sec+36,(U[]){0,0x60000020,0x40000040,0xc0000040,0x60000020}[j]);
  }
  assert(imagePermissions(pe,protect,pe) && seen==5);
  seen=0;
  assert(!imagePermissions(pe,fail,pe) && seen==2);
  bad(0,1);bad(60,4096);bad(BASE,1);bad(BASE+4,0x8866);
  bad(BASE+4,0xffff8664);bad(BASE+24,0x10b);bad(BASE+20,4096);
  bad(BASE+56,512);bad(BASE+80,0xfffff000);bad(BASE+80,16384);
  bad(BASE+84,8192);
  bad(SECTIONS+8,4097);bad(SECTIONS+12,0);bad(SECTIONS+36,0xe0000020);
  bad(SECTIONS+40+12,4096);bad(SECTIONS+40+12,4097);
  bad(SECTIONS+120+8,0xffffffff);bad(SECTIONS+120+8,0);
  seen=0;
  assert(imagePermissions(pe,protect,pe) && seen==5);
  puts("PASS kernel PE section bounds, RX, R-NX, RW-NX, overlap and cancellation");
}
