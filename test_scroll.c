#include <assert.h>
#include <stdio.h>
#include <string.h>
static int min(int a,int b) { return a<b ? a : b; }
static int max(int a,int b) { return a>b ? a : b; }
static int clamp(int x,int a,int b) { return min(b,max(x,a)); }
static int step(char *s,int p) { return p+1+((unsigned char)s[p]>=192); }
#include "scroll_geometry.h"
#include "note_layout.h"

static void tracks(void) {
  assert(!scrollBar(0,0,500,0,1,1).limit);
  assert(!scrollBar(0,0,500,8,8,1).limit);
  assert(!scrollBar(0,0,16,500,8,1).limit);
  int sizes[]={9,16,38,765,49152,131072};
  for (int h=27;h<=2160;h++) for (int i=0;i<6;i++) {
    int total=sizes[i];
    ScrollBar b=scrollBar(100,30,h,total,8,0);
    assert(b.thumb>=26 && b.thumb<h && !b.offset && b.limit==total-8);
    assert(!scrollPage(b,30+b.thumb-1));
    assert(scrollPage(b,30+b.thumb)==min(8,b.limit));
    assert(scrollDrag(b,4000)==b.limit && !scrollDrag(b,-4000));
    int prior=0;
    for (int dy=0;dy<=h-b.thumb;dy++) {
      int pos=scrollDrag(b,dy);
      assert(pos>=prior && pos<=b.limit);
      ScrollBar d=scrollBar(100,30,h,total,8,pos);
      assert(d.offset>=0 && d.offset+d.thumb<=h);
      assert(scrollDrag(d,0)==pos && scrollPage(d,30+d.offset)==pos);
      prior=pos;
    }
    assert(prior==b.limit);
    b=scrollBar(100,30,h,total,8,1000000);
    assert(b.offset+b.thumb==h && scrollDrag(b,-3000)==0);
    assert(scrollPage(b,30+b.offset-1)==max(0,b.limit-8));
  }
}

static void editor(void) {
  char text[]="аБвг\n1234567\nabcd";
  for (int cols=1;cols<=44;cols++) {
    for (int p=0;;p=step(text,p)) {
      NoteLayout l=noteLayout(text,p,cols);
      assert(l.row>=0 && l.row<l.count && l.column<cols);
      assert(noteOffset(text,cols,l.row,l.column)==p);
      for (int n=1;n<20;n++) {
        int start=noteFirst(l,100,n,1);
        assert(start<=l.row && l.row<start+n);
        assert(!noteFirst(l,0,n,0));
        assert(noteFirst(l,100,n,0)==max(0,l.count-n));
      }
      if (!text[p]) break;
    }
  }
  static char longFile[131072];
  memset(longFile,'\n',sizeof longFile-1);
  NoteLayout l=noteLayout(longFile,131071,62);
  assert(l.count==131072 && l.row==131071 && l.column==0);
  assert(noteFirst(l,0,11,1)==131061 && !noteFirst(l,0,11,0));
  assert(noteOffset(longFile,62,131071,0)==131071);
}
int main(void) {
  tracks();
  editor();
  puts("PASS monotone scrollbar, thumb bounds, paging, UTF-8 cursor and 131072 text rows");
}
