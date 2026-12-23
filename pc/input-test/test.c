#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
typedef L (*Fn)(void*, ...);
static Fn *keys,*services;
static int ru;
static int held, lock, mx,my,buttons,clk,count,logbuf[32];
static void notify(char *s) { puts(s); }
static void key(int k){ assert(count < 32);logbuf[count++]=k; }
static int clamp(int v,int min,int max){ return v < min ? min : v>max ? max : v; }
static void mouse(int dx,int dy,int ms){ mx+=dx;my+=dy;held=ms;if(ms)buttons=ms;clk++; }
enum { W = 1280, H = 800 };
static void pointerAt(int px,int py,int state){mouse(px-mx,py-my,state);}
static int wheel;
static int pointerScroll(int rows){wheel+=rows;return rows!=0;}
#include "../build/pcinput.h"
static int queueSize;
static PcKeyData queued;
static L readKey(void *input, ...){
 (void)input;
 if (!queueSize) return 1;
 va_list args;va_start(args,input);PcKeyData *k=va_arg(args,PcKeyData*);va_end(args);
 *k=queued;queueSize--;return 0;
}
static PcPointer *simple, *tablet;
static L findPointer(void *guid, ...) {
 va_list args;va_start(args,guid);(void)va_arg(args,int);
 PcPointer **out=va_arg(args,PcPointer**);va_end(args);
 *out=guid==pcPointerGuid?simple:tablet;
 return !*out;
}
static AbsoluteState sample;
static int absoluteQueue;
static L readAbsolute(void *ptr, ...) {
 if(!absoluteQueue)return 1;
 va_list args;va_start(args,ptr);AbsoluteState *s=va_arg(args,AbsoluteState*);va_end(args);
 *s=sample;absoluteQueue--;return 0;
}
static int pointerQueue;
static L readMouse(void *ptr,...){
 if(!pointerQueue)return 1;
 va_list args;va_start(args,ptr);PcPointerState *s=va_arg(args,PcPointerState*);va_end(args);
 *s=(PcPointerState){.x=5,.y=-2,.z=1,.left=1};pointerQueue--;return 0;
}
static void emit(int scan,int u,U mods) {
 queueSize=1;count=0;queued=(PcKeyData){.scan=scan,.unicode=u,.modifiers=mods};
 assert(pcInputPoll()==1);assert(pcInputPoll()==0);
}
int main(){
 Fn serv[50]={0};Fn in[2]={0,readKey}; L table[16]={0};
 keys=in;services=serv;pcInputInit(table);
 const char *a="__1234567890-=__qwertyuiop[]__asdfghjkl;'`_\\zxcvbnm,./";
 const char *b="__!@#$%^&*()_+__QWERTYUIOP{}__ASDFGHJKL:\"~_|ZXCVBNM<>?";
 for(int c=32;c<127;c++){
  emit(0,c,0);
  assert(count==2||count==4);
  int code=logbuf[count==4];assert(code==57||(code>=2&&code<54));
  int processed=code==57?' ':(count==4?b:a)[code];assert(processed==c);
 }
 for(int i=1;i<=12;i++){emit(i+10,0,0);assert(logbuf[0]==(i<=10?58+i:76+i));}
 emit(0,'A',0x80000004u);assert(logbuf[0]==29&&logbuf[1]==30&&logbuf[3]==157);
 emit(0,3,0);assert(logbuf[0]==29&&logbuf[1]==46);
 emit(0,'w',0);assert(logbuf[0]==17);
 PcChord chord={0};
 count=0;
 assert(!pcChord(&chord,64,0) && pcChord(&chord,0,0));
 assert(count==2 && logbuf[0]==91 && logbuf[1]==219);
 assert(pcChord(&chord,17,0) && !pcChord(&chord,17,0) && !pcChord(&chord,0,0));
 assert(count==6 && logbuf[2]==42 && logbuf[3]==56);
 ru=1;count=0;
 assert(pcDispatch(&(PcKeyData){.unicode=';',.toggle=0x84}));
 assert(count==4 && logbuf[0]==42 && logbuf[1]==39);
 ru=0;
 emit(7,0,0);emit(3,0,0);emit(2,0,0);emit(0,'w',0);
 assert(mx==16 && my==15);
 emit(0,13,0);assert(buttons==1&&clk==5&&!held);
 emit(0,8,0);assert(buttons==2&&!held);
 emit(0,32,0);assert(held==1);emit(23,0,0);assert(held==0);
 emit(23,0,0);assert(logbuf[0]==1);
 emit(0,7,0);assert(pcMouseKeys);emit(0,'g',0x80000004u);assert(!pcMouseKeys);
 PcPointerMode mode={8,8,0,1,1};PcPointer ptr={.read=readMouse,.mode=&mode};serv[40]=findPointer;simple=&ptr;
 pointerQueue=1;assert(pcInputPoll());assert(held==1&&mx==21&&my==13);
 assert(wheel==-1);
 AbsoluteMode bounds={.minX=100,.maxX=1100,.minY=100,.maxY=1100};
 PcPointer pen={.read=readAbsolute,.mode=&bounds};tablet=&pen;
 sample=(AbsoluteState){.x=600,.y=600,.buttons=2};absoluteQueue=1;
 assert(pcInputPoll()&&mx==640&&my==400&&held==3);
 simple=0;assert(pcInputPoll()&&held==2);
 sample.x=0;sample.y=9000;absoluteQueue=1;
 assert(pcInputPoll()&&mx==0&&my==799&&held==2);
 tablet=0;assert(pcInputPoll()&&!held);
 assert(pointerPixelAt(1ULL<<63,0,~0ULL,1280)==640);
 bounds.maxX=bounds.minX;tablet=&pen;absoluteQueue=1;
 assert(!pcInputPoll()&&absoluteQueue==1);
 puts("Passed absolute positioning, wheel, mixed buttons and disconnect");
 puts("Passed printable ASCII, F1-12, modifiers, keyboard mouse, firmware pointer, no-event polls");
}
