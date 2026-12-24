// Exercise both the installed (5) and Live (6) columns with the same helpers.
#include <assert.h>
#include <stdio.h>
static int min(int a,int b) { return a<b?a:b; }
static int max(int a,int b) { return a>b?a:b; }
#include "desktop_selection.h"

static void choices(void) {
  ShortcutSet s={0,-1,-1};
  assert(shortcutFirst(0)==-1);
  shortcutChoose(&s,1,0,1);
  assert(s.bits==2 && s.anchor==1 && s.cursor==1);
  shortcutChoose(&s,4,0,1);
  assert(s.bits==30 && s.anchor==1 && s.cursor==4);
  shortcutChoose(&s,0,0,1);
  assert(s.bits==3 && s.anchor==1 && s.cursor==0);
  shortcutChoose(&s,4,1,0);
  assert(s.bits==19 && s.anchor==4);
  shortcutChoose(&s,3,1,1);
  assert(s.bits==27 && s.cursor==3);
  shortcutChoose(&s,4,1,0);
  assert(s.bits==11 && shortcutFirst(s.bits)==0);
  shortcutChoose(&s,2,0,0);
  assert(s.bits==4 && s.cursor==2 && s.anchor==2);
}

static void directional(void) {
  // Reverse each axis independently, including rectangles that touch one
  // pixel of a tile. The gap immediately below the tile must stay empty.
  for (int i=0;i<SHORTCUT_COUNT;i++) {
    ShortcutRect t=shortcutTile(i);
    for (int y=t.y-1;y<=t.y+t.h;y++) {
      for (int x=0;x<=t.x+t.w;x++) {
        int bottom=y+5,right=x+6;
        int touched=x<t.x+t.w && right>=t.x && y<t.y+t.h;
        for (int direction=0;direction<4;direction++) {
          ShortcutSet s={0,-1,-1};
          ShortcutDrag d;
          shortcutBegin(&d,&s,direction&1?x:right,direction&2?y:bottom,0,0);
          shortcutMove(&d,&s,direction&1?right:x,direction&2?bottom:y,SHORTCUT_ALL);
          assert(d.pressed && d.moved);
          assert(d.area.x==x && d.area.y==y && d.area.w==7 && d.area.h==6);
          assert(s.bits==(touched?1u<<i:0));
        }
      }
    }
  }
}

static void sweep(void) {
  for (unsigned initial=0;initial<=SHORTCUT_ALL;initial++) {
    for (int mode=0;mode<3;mode++) {
      ShortcutSet s={initial,0,0};
      ShortcutDrag d;
      shortcutBegin(&d,&s,124,0,mode==1,mode==2);
      shortcutMove(&d,&s,121,3,SHORTCUT_ALL);
      assert(!d.moved && s.bits==(mode?initial:0));
      for (int n=0;n<2*SHORTCUT_COUNT;n++) {
        int i=n<SHORTCUT_COUNT ? n : 2*SHORTCUT_COUNT-n-1;
        unsigned touched=((1u<<(i+1))-1)&~4u;
        unsigned result=mode==1 ? initial^touched : mode==2 ? initial|touched : touched;
        for (int repeat=0;repeat<3;repeat++) {
          shortcutMove(&d,&s,0,shortcutTile(i).y,SHORTCUT_ALL&~4u);
          assert(s.bits==result && d.before.bits==initial);
          assert(s.cursor==shortcutFirst(result));
        }
      }
      shortcutMove(&d,&s,3839,2103,SHORTCUT_ALL);
      assert(s.bits==(mode?initial:0));
      shortcutMove(&d,&s,0,2103,SHORTCUT_ALL);
      assert(s.bits==(mode==1 ? SHORTCUT_ALL^initial : SHORTCUT_ALL));
    }
  }
}

int main(void) {
  choices();
  directional();
  sweep();
  printf("PASS %d shortcuts, direction, threshold, modifiers, occlusion and reversals\n",SHORTCUT_COUNT);
}
