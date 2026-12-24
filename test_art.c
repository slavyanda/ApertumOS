// Exercise the same wallpaper and sprite rasterizers as the desktop.
// -DPC_PREVIEW selects the firmware application IDs without Browser.
// An optional output path receives a 1280x800 PPM gallery for visual checks.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef PC_PREVIEW
#define APERTUM_VM
#endif

typedef unsigned int U;
typedef unsigned char B;
static int W,H;
static U *buf[2160];
enum {
  HOME, FILES, NOTE, TERM, SET, TIMER, CALC, PAINT, VIEW, GAMES,
#ifdef APERTUM_VM
  BROWSER,
#endif
  BUILTIN, APP_END=BUILTIN+4
};
static U accent[APP_END]={[BUILTIN]=0x78efdc,0xffcb98,0xffadc8,0xacebff};
static int min(int a,int b) { return a<b ? a : b; }
static int max(int a,int b) { return a>b ? a : b; }
static int clamp(int x,int a,int b) { return min(max(x,a),b); }
static U mix(U a,U b,int t) {
  t=clamp(t,0,256);
  return ((((a&0xff00ff)*(256-t)+(b&0xff00ff)*t)>>8)&0xff00ff) |
         ((((a&0xff00)*(256-t)+(b&0xff00)*t)>>8)&0xff00);
}
#include "desktop_art.h"
#include "shell_icons.h"

static void gallery(const char *path) {
  FILE *out=fopen(path,"wbx");
  assert(out);
  fprintf(out,"P6\n%d %d\n255\n",W,H);
  for (int j=0;j<H;j++)
    for (int i=0;i<W;i++) {
      U c=buf[j][i];
      putc(c>>16,out);
      putc((c>>8)&255,out);
      putc(c&255,out);
    }
  assert(!ferror(out));
  assert(fclose(out)==0);
}

static void checkMode(int w,int h,const char *path) {
  W=w; H=h;
  // Separate allocations expose even a one-pixel row overrun under ASan.
  for (int j=0;j<H;j++) {
    buf[j]=malloc(W*sizeof(U));
    assert(buf[j]);
    memset(buf[j],255,W*sizeof(U));
  }
  waveWallpaper();
  U *expected=malloc(W*H*sizeof *expected);
  assert(expected);
  for (int y=0;y<H;y++) {
    memcpy(expected+y*W,buf[y],W*sizeof *expected);
    memset(buf[y],0,W*sizeof *expected);
  }
  // Compute stripes in reverse order, without sharing sweep history.
  for (int j=8;j;j--) waveRows(H*(j-1)/8,H*j/8);
  for (int y=0;y<H;y++) assert(!memcmp(expected+y*W,buf[y],W*sizeof *expected));
  free(expected);
  for (int j=0;j<H;j++)
    for (int i=0;i<W;i++) assert(buf[j][i] <= 0xffffff);
  assert(buf[0][0]!=buf[0][W-1] && buf[0][0]!=buf[H-1][0]);
  for (int a=0;a<ICON_COUNT;a++) {
    int x=24+a*48;
    U before=buf[24][x];
    icon(a,x,24);
    assert(buf[24][x]==before); // transparent corner
    int opaque=0,partial=0;
    for (int j=0;j<ICON_SIZE;j++)
      for (int i=0;i<ICON_SIZE;i++) {
        U coverage=symbolCache[a][j][i]>>24;
        assert(coverage<=16);
        opaque+=coverage==16;
        partial+=coverage && coverage<16;
      }
    assert(opaque>150 && partial>5);
  }
  assert(buf[36][24+TERM*48+6]==0x80dafb);
  assert(buf[36][24+NOTE*48+6]==0xaab8ff);
  if (path) gallery(path);
  for (int a=-1;a<=ICON_COUNT;a++) {
    icon(a,-12,-12);
    icon(a,W-3,H-3);
    icon(a,W+2,H+2);
  }
  for (int j=0;j<H;j++) free(buf[j]);
}

int main(int argc,char **argv) {
  const int modes[][2]={{1024,720},{1024,768},{1280,800},{1366,768},{1920,1080},
                        {2560,1440},{3840,2160},{3840,720},{1024,2160}};
  for (size_t i=0;i<sizeof modes/sizeof modes[0];i++)
    checkMode(modes[i][0],modes[i][1],argc==2 && modes[i][0]==1280 ? argv[1] : NULL);
  printf("PASS Wave wallpaper at 9 resolutions and %d clipped, antialiased symbols\n",ICON_COUNT);
}
