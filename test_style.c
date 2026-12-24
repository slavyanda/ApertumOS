// Differential compositor test. Each row is a separate allocation so
// AddressSanitizer also catches horizontal writes into adjacent rows.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int U;
enum { W=127, H=89 };
static U *actual[H], *expected[H], **buf;
static U seed=17;
U rnd(void) { return seed=1664525u*seed+1013904223u; }
static int min(int a,int b) { return a<b ? a : b; }
static int max(int a,int b) { return a>b ? a : b; }
static int clamp(int x,int a,int b) { return min(max(x,a),b); }
static U mix(U a,U b,int t) {
  t=clamp(t,0,256);
  return ((((a&0xff00ff)*(256-t)+(b&0xff00ff)*t)>>8)&0xff00ff) |
         ((((a&0xff00)*(256-t)+(b&0xff00)*t)>>8)&0xff00);
}
#include "style.h"

// Reference rasterizer before splitting each row into corner and fill spans.
static void referenceGlass(int x, int y, int w, int h, int r, U color, int alpha) {
  r = min(r, min(w, h) / 2);
  for (int j = max(0, -y); j < min(h, H - y); j++) {
    int dy = max(0, r * 2 - 1 - 2 * min(j, h - 1 - j));
    int edge = dy ? r : 0;
    for (int i = max(0, -x); i < min(w, W - x); i++) {
      int a = alpha;
      if (i < edge || i >= w - edge) {
        int dx = r * 2 - 1 - 2 * min(i, w - 1 - i);
        int d = 4 * r * r - dx * dx - dy * dy;
        if (d <= -4 * r)
          continue;
        if (d < 4 * r)
          a = a * (d + 4 * r) / (8 * r);
      }
      U *p = &buf[y + j][x + i];
      *p = a == 256 ? color : mix(*p, color, a);
    }
  }
}
static void referenceSurface(int x, int y, int w, int h, U c, int active) {
  // Evaluate the old shadow formula everywhere. The old jump to w-18
  // could loop back to the same pixel if the window was narrower than 36.
  if (!solid) {
    for (int j = max(-10, -y); j < min(h + 22, H - y); j++) {
      int dy = max(0, max(24 - j, j - h + 25));
      for (int i = max(-16, -x); i < min(w + 16, W - x); i++) {
        int dx = max(0, max(18 - i, i - w + 19));
        int d = dx * dx + dy * dy;
        int a = clamp(34 * 34 - d, 0, 832) * clamp(d, 0, 324) / 324;
        if (a) {
          U *p = &buf[y + j][x + i];
          *p = mix(*p, 0x030916, a * a / 6400);
        }
      }
    }
  }
  referenceGlass(x, y, w, h, 18, active ? mint : muted, solid ? 256 : 65);
  referenceGlass(x + 1, y + 1, w - 2, h - 2, 17, c, solid || !palette ? 256 : 232);
}

int main(void) {
  (void)dunes; (void)aurora;  // Background generators are independent of glass.
  for (int j=0;j<H;j++) {
    actual[j]=malloc(W*sizeof(U));
    expected[j]=malloc(W*sizeof(U));
    if (!actual[j] || !expected[j]) return 2;
    for (int i=0;i<W;i++) expected[j][i]=actual[j][i]=rnd()&0xffffff;
  }
  for (int n=0;n<12000;n++) {
    palette=n%3;
    solid=(n/3)%2;
    colors();
    int x=(int)(rnd()%224)-84, y=(int)(rnd()%168)-68;
    int w=rnd()%207, h=rnd()%154, r=rnd()%50;
    int alpha=n%5==0 ? 256 : n%5==1 ? 0 : (int)(rnd()%257);
    U c=rnd()&0xffffff;
    int active=(n/6)%2, layer=(n/12)%2, asCard=!layer && n%19==0;
    if (asCard) { r=9; alpha=256; }
    if (n%7==0) { x=-1; y=-1; w=W+2; h=H+2; }
    if (n%17==0) { x=26; y=4; w=n%39; h=60; }
    if (n%23==0) { x=-4; y=7; w=W; h=n%39; }
    buf=expected;
    if (layer) referenceSurface(x,y,w,h,c,active);
    else referenceGlass(x,y,w,h,r,c,alpha);
    buf=actual;
    if (layer) surface(x,y,w,h,c,active);
    else if (asCard) card(x,y,w,h,c);
    else glass(x,y,w,h,r,c,alpha);
    for (int j=0;j<H;j++) {
      if (!memcmp(actual[j],expected[j],W*sizeof(U))) continue;
      for (int i=0;i<W;i++) {
        if (actual[j][i]==expected[j][i]) continue;
        fprintf(stderr,"%s #%d rect=(%d,%d %dx%d) radius=%d alpha=%d palette=%d solid=%d"
                       " pixel (%d,%d) got=%x expected=%x\n",
                layer?"surface":"glass",n,x,y,w,h,r,alpha,palette,solid,
                i,j,actual[j][i],expected[j][i]);
        return 1;
      }
    }
  }
  for (int j=0;j<H;j++) {
    free(actual[j]);
    free(expected[j]);
  }
  puts("12000 glass and surface comparisons passed across all six theme/opacity combinations");
  return 0;
}
