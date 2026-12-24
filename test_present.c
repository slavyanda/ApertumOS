// Compare disjoint dirty spans against the scalar definition. Pre-fill
// VRAM with arbitrary pixels to catch writes outside the changed set.
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int U;
typedef unsigned long long L;
static U swapRGB,seed;
#include "present.h"
static U next(void) {
  seed=seed*1664525u+1013904223u;
  return seed;
}
enum { WIDTH=193, HEIGHT=5, PITCH=WIDTH+9 };
static U input[HEIGHT][WIDTH],last[HEIGHT][WIDTH],expected[HEIGHT][WIDTH],
         video[HEIGHT][PITCH],reference[HEIGHT][PITCH];
int main(void) {
  for (int k=0;k<8192;k++) {
    int left=next()%WIDTH,right=left+next()%(WIDTH+1-left);
    int top=next()%HEIGHT,bottom=top+next()%(HEIGHT+1-top);
    int valid=k%5!=0;
    swapRGB=k&1;
    Damage d={right,bottom,left,top},want=d;
    for (int y=0;y<HEIGHT;y++) {
      for (int x=0;x<PITCH;x++) video[y][x]=reference[y][x]=next();
      for (int x=0;x<WIDTH;x++) {
        U v=next()&0xffffff;
        last[y][x]=expected[y][x]=v;
        input[y][x]=(next()>>21)<(1u<<(k%12)) ? v^0xf0f0f0:v;
      }
    }
    for (int y=top;y<bottom;y++) {
      presentRow(input[y],last[y],video[y],y,left,right,valid,&d);
      for (int x=left;x<right;x++) {
        U c=input[y][x];
        if (valid && expected[y][x]==c) continue;
        expected[y][x]=c;
        reference[y][x]=swapRGB ? (c&0xff00)|((c&255)<<16)|(c>>16):c;
        if (want.left>x) want.left=x;
        if (want.top>y) want.top=y;
        if (want.right<=x) want.right=x+1;
        want.bottom=y+1;
      }
    }
    assert(!memcmp(expected,last,sizeof last));
    assert(!memcmp(reference,video,sizeof video));
    assert(!memcmp(&d,&want,sizeof d));
  }
  puts("PASS 8192 dirty rectangles, BGR/RGB and unaligned spans");
}
