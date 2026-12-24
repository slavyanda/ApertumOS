// Built-in application and APX1 SDK example. The plotting code receives
// only its own surface. Mouse coordinates are relative to that surface.
#include "draw.h"
#include "curve.h"
typedef struct {
  Curve curve;
  ApView view;
  ApWord *pixels;
  int ox,oy,scale,mark,used,editing,error;
  char formula[CURVE_MAX+1],applied[CURVE_MAX+1];
} Graph;
static void pixel(Graph *g,int x,int y,ApWord c) {
  if ((ApWord)x<APG_W && (ApWord)y<APG_H) g->pixels[y*APG_W+x]=c;
}
static void blend(Graph *g,int x,int y,ApWord a) {
  if ((ApWord)x>=APG_W || (ApWord)y>=APG_H) return;
  ApWord *p=g->pixels+y*APG_W+x,t=0x44e5bf,c=*p;
  *p=((((t&0xff00ff)*a+(c&0xff00ff)*(256-a))>>8)&0xff00ff)|
      ((((t&0x00ff00)*a+(c&0x00ff00)*(256-a))>>8)&0x00ff00);
}
static void small(Graph *g,int x,int y,int n) {
  static const unsigned short digits[]={
    075557,026227,071747,071717,055711,074717,074757,071111,075757,075717,000700
  };
  if (n<0) { small(g,x+8,y,-n); n=10; }
  else if (n>=10) {
    small(g,x,y,n/10);
    for (int j=n;j>=10;j/=10) x+=8;
    n%=10;
  }
  for (int j=0;j<10;j++) for (int i=0;i<6;i++)
    if (digits[n]&(1u<<(14-j/2*3-i/2))) pixel(g,x+i,y+j,0xabc4de);
}
static void grid(Graph *g) {
  int sx=g->scale;
  while (sx<42) sx*=2;
  for (int y=0;y<APG_H;y++) {
    int cy=(y-g->oy)%sx;
    for (int x=0;x<APG_W;x++) {
      int cx=(x-g->ox)%sx;
      g->pixels[y*APG_W+x]=(x==g->ox || y==g->oy)?0x567c9c:(!cx || !cy)?0x203e58:
          (!(cx%12) && !(cy%12))?0x2a4662:0x102840;
    }
  }
  for (int x=0;x<APG_W-25;x++) {
    if ((x-g->ox)%sx) continue;
    small(g,x+4,APG_H-15,(x-g->ox)/g->scale);
  }
  for (int y=15;y<APG_H-20;y++) {
    if ((y-g->oy)%sx || y==g->oy) continue;
    small(g,5,y-12,(g->oy-y)/g->scale);
  }
}
static void stroke(Graph *g,int x,int y) {
  for (int j=-1;j<=1;j++) for (int i=-1;i<=1;i++)
    blend(g,x+i,y+j,i && j?44:(i||j)?145:256);
}
static void render(Graph *g) {
  grid(g);
  int previous=0,connected=0;
  for (int px=0;px<APG_W;px++) {
    double y;
    if (!curveSample(&g->curve,(px-g->ox)/(double)g->scale,&y)) {
      connected=0;
      continue;
    }
    y=g->oy-g->scale*y;
    if (y<-APG_H || y>2*APG_H) { connected=0; continue; }
    int py=(int)(y+(y<0?-.5:.5));
    // Check the midpoint before joining distant samples across an asymptote.
    if (connected && absolute(py-previous)>6) {
      double m;
      if (!curveSample(&g->curve,(px-.5-g->ox)/g->scale,&m) ||
          absolute(g->oy-g->scale*m-(py+previous)*.5)>8) connected=0;
    }
    if (connected) {
      int steps=(int)absolute(py-previous);
      for (int j=1;j<steps;j++)
        stroke(g,px-(j*2<steps),previous+(py>previous?j:-j));
    }
    stroke(g,px,py);
    previous=py;
    connected=1;
  }
  if (g->mark>=0) {
    int x=g->mark;
    for (int y=0;y<APG_H;y+=3) pixel(g,x,y,0xffcb70);
    double y;
    if (curveSample(&g->curve,(x-g->ox)/(double)g->scale,&y)) {
      y=g->oy-g->scale*y;
      if (y>=0 && y<APG_H) for (int j=-5;j<=5;j++) for (int i=-5;i<=5;i++)
        if (j*j+i*i<=25) pixel(g,x+i,(int)(y+.5)+j,j*j+i*i>10?0xffcb70:0x102840);
    }
  }
}
static void fixed(ApRow *r,double x) {
  if (x<0) { add(r,"-"); x=-x; }
  if (x>1000000) { add(r,">10^6"); return; }
  ApWord value=(ApWord)(x*100+.5);
  number(r,value/100); add(r,".");
  if (value%100<10) add(r,"0");
  number(r,value%100);
}
static void update(ApCall *q,Graph *g) {
  zero(&g->view,sizeof g->view);
  ApRow *r=line(&g->view,0,g->error?AP_COLOR_ALERT:AP_COLOR_ACCENT);
  add(r,"y = "); add(r,g->editing?g->formula:g->applied);
  if (g->editing) add(r,"_");
  r=line(&g->view,11,g->error?AP_COLOR_ALERT:AP_COLOR_DIM);
  if (g->editing)
    add(r,g->error?"Проверьте формулу. Enter   повторить   F7   отменить":
        "x  pi  + - * / ^  sin cos sqrt abs     Enter   построить");
  else if (g->mark>=0) {
    double x=(g->mark-g->ox)/(double)g->scale,y;
    add(r,"x = "); fixed(r,x); add(r,"       y = ");
    if (curveSample(&g->curve,x,&y)) fixed(r,y); else add(r,"нет значения");
    add(r,"      Home   сброс");
  } else add(r,"Enter   формула    Стрелки   сдвиг    +/-   масштаб");
  show(q,&g->view);
  if (!g->editing) {
    render(g);
    blit(q,(ApRect){0,0,APG_W,APG_H});
  }
}
static void reset(Graph *g) {
  g->ox=APG_W/2;
  g->oy=APG_H/2;
  g->scale=48;
  g->mark=-1;
}
static void accept(Graph *g) {
  Curve c;
  if (!curveCompile(&c,g->formula)) { g->editing=g->error=1; return; }
  moveBytes(g->applied,g->formula,g->used+1);
  moveBytes(&g->curve,&c,sizeof c);
  g->editing=g->error=0;
  g->mark=-1;
}
__attribute__((section(".entry")))
void start(ApCall *q,Graph *g,const unsigned char *initial) {
  g->pixels=drawing(q);
  if (!g->pixels) {
    add(line(&g->view,0,AP_COLOR_ALERT),"Нет памяти для графика");
    show(q,&g->view);
    waitFor(q,0);
    return;
  }
  reset(g);
  const char *formula="sin(x)+cos(2*x)/2";
  if (*initial) formula=(const char *)initial;
  while (g->used<CURVE_MAX && formula[g->used]) {
    char c=formula[g->used];
    g->formula[g->used++]=(c>=32 && c<127)?c:'?';
  }
  accept(g);
  for (;;) {
    update(q,g);
    ApWord key=waitFor(q,0);
    if (!key) continue;
    g->error=0;
    if (key==AP_SCAN+65 || (!g->editing && key==AP_SCAN+28)) {
      g->editing=!g->editing;
      g->used=sizeOf(g->applied);
      moveBytes(g->formula,g->applied,g->used+1);
    } else if (key==AP_SCAN+28) accept(g);
    else if (key==AP_SCAN+14) {
      g->editing=1;
      if (g->used) g->formula[--g->used]=0;
    } else if (!g->editing && (key&APG_POINT)) g->mark=key&1023;
    else if (!g->editing && key==AP_SCAN+71) reset(g);
    else if (!g->editing && (key=='+' || key=='=' || key=='-')) {
      int scale=key=='-'?g->scale/2:g->scale*2;
      if (scale>=3 && scale<=192) {
        g->ox=APG_W/2+(g->ox-APG_W/2)*scale/g->scale;
        g->oy=APG_H/2+(g->oy-APG_H/2)*scale/g->scale;
        g->scale=scale;
      }
    } else if (key>=32 && key<127) {
      if (!g->editing) g->used=0;
      g->editing=1;
      if (g->used<CURVE_MAX) {
        g->formula[g->used++]=(char)key;
        g->formula[g->used]=0;
      }
    } else if (!g->editing) {
      if (key==AP_SCAN+75 && g->ox<2000) g->ox+=24;
      if (key==AP_SCAN+77 && g->ox>-2000) g->ox-=24;
      if (key==AP_SCAN+72 && g->oy<2000) g->oy+=24;
      if (key==AP_SCAN+80 && g->oy>-2000) g->oy-=24;
    }
  }
}
