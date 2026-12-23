// clang -std=c11 -Wall -Wextra -fsanitize=address,undefined usb-test/hid.c -o /tmp/apt-hid
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
typedef L (*Fn)(void *,...);
static Fn *keys,*services;
static int ru;
static int held,lock,mx,my,make[64],num,move;
static void key(int k){assert(num<64);make[num++]=k;}
static void mouse(int dx,int dy,int state){mx+=dx;my+=dy;held=state;move++;}
static void notify(char *s){(void)s;}
static int clamp(int n,int a,int b){return n<a?a:n>b?b:n;}
enum { W = 1280, H = 800 };
static void pointerAt(int px,int py,int state){mouse(px-mx,py-my,state);}
static int wheel;
static int pointerScroll(int rows){wheel+=rows;return rows!=0;}
#include "../build/pcinput.h"
#include "../build/usb_hid.h"
typedef L (*Callback)(void *,L,void *,U);
typedef struct {
  HidIo io;
  HidInterface desc;
  HidEndpoint ep[2];
  int present,owned,busy,requests,cancel,fail,restores,protocol;
  Callback callback;void *ctx;
} Device;
static Device dev[6];
static void *handles[6],*agent=(void*)123;
static int freed;
static void valid(U *g){
  const B guid[]={0xd6,0x68,0x2f,0x2b,0xd2,0x0c,0xcf,0x44,0x8e,0x8b,0xbb,0xa2,0x0b,0x1b,0x5b,0x75};
  assert(!memcmp(g,guid,16));
}
static L list(void *arg,...){
  assert(arg==(void*)2);
  va_list ap;va_start(ap,arg);valid(va_arg(ap,U*));assert(!va_arg(ap,int));
  L *n=va_arg(ap,L*);void ***p=va_arg(ap,void***);va_end(ap);
  *n=0;
  for(int i=0;i<6;i++)if(dev[i].present)handles[(*n)++]=&dev[i];
  if(!*n)return 0x800000000000000eULL;
  *p=handles;return 0;
}
static L release(void *p,...){assert(p==handles);freed++;return 0;}
static L openDevice(void *h,...){
  Device *d=h;
  va_list ap;va_start(ap,h);valid(va_arg(ap,U*));HidIo **io=va_arg(ap,HidIo**);
  assert(va_arg(ap,void*)==agent && va_arg(ap,void*)==d && va_arg(ap,U)==0x10);
  va_end(ap);
  assert(d->present&&!d->owned);
  if(d->busy)return 0x800000000000000fULL;
  d->owned=1;*io=&d->io;return 0;
}
static L closeDevice(void *h,...){
  Device *d=h;
  va_list ap;va_start(ap,h);valid(va_arg(ap,U*));
  assert(va_arg(ap,void*)==agent && va_arg(ap,void*)==d);va_end(ap);
  assert(d->owned);
  d->owned=0;return 0;
}
static L lookup(void *h,...){
  Device *d=h;
  va_list ap;va_start(ap,h);valid(va_arg(ap,U*));HidIo **io=va_arg(ap,HidIo**);va_end(ap);
  if(!d->present)return 1;
  *io=&d->io;return 0;
}
static L interface(void *h,...){
  Device *d=h;assert(d->owned);
  va_list ap;va_start(ap,h);*va_arg(ap,HidInterface*)=d->desc;va_end(ap);
  return 0;
}
static L endpoint(void *h,...){
  Device *d=h;assert(d->owned);
  va_list ap;va_start(ap,h);U i=va_arg(ap,U);assert(i<d->desc.endpoints);
  *va_arg(ap,HidEndpoint*)=d->ep[i];va_end(ap);return 0;
}
static L control(void *h,...){
  Device *d=h;assert(d->owned&&d->present);
  va_list ap;va_start(ap,h);
  HidRequest *req=va_arg(ap,HidRequest*);
  U dir=va_arg(ap,U),timeout=va_arg(ap,U);
  B *value=va_arg(ap,B*);
  L n=va_arg(ap,L);
  U *result=va_arg(ap,U*);
  va_end(ap);
  if(req->request==6)return 1; // no report descriptor: exercise Boot fallback
  assert(req->index==d->desc.number && timeout==100);
  *result=0;
  if(req->type==0xa1){
    assert(req->request==3 && !req->value && req->length==1 && !dir && value && n==1);
    *value=(B)d->protocol;
    return d->fail==3;
  }
  assert(req->type==0x21 && req->request==11 && req->value<2 && !req->length);
  assert(dir==2&&!value&&!n);
  if(!req->value)d->requests++;
  else d->restores++;
  if(d->fail==1)*result=2;
  else d->protocol=req->value;
  return 0;
}
static L async(void *h,...){
  Device *d=h;assert(d->owned&&d->present);
  va_list ap;va_start(ap,h);
  assert(va_arg(ap,int)==0x81);
  if(va_arg(ap,int)){
    assert(va_arg(ap,L)==10 && va_arg(ap,L)==d->ep[1].packet);
    d->callback=va_arg(ap,Callback);d->ctx=va_arg(ap,void*);
  }else{
    d->cancel++;d->callback=0;
  }
  va_end(ap);return d->fail==2;
}
static void submit(int i,B *p,L n,U status){
  Device *d=dev+i;
  assert(d->callback&&!d->callback(p,n,d->ctx,status));
}
static void kbd(int mod,int a,int b){
  B report[8]={mod,0,a,b};submit(0,report,sizeof report,0);
}
static void ptr(int btn,int dx,int dy){
  B report[3]={btn,dx,dy};submit(1,report,3,0);
}
static void check(int code,int k){
  num=0;kbd(0,code,0);kbd(0,0,0);
  assert(usbHidPoll()&&num==2&&make[0]==k&&make[1]==k+128);
}
static void testReports(void){
  // Synthetic Mouse/Pointer report: ID, 3 buttons, 5 padding bits,
  // unsigned 16-bit X/Y (0..32767), signed wheel.
  B desc[]={
    5,1,9,2,0xa1,1,0x85,7,9,1,0xa1,0,
    5,9,0x19,1,0x29,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,
    0x75,5,0x95,1,0x81,1,
    5,1,9,0x30,9,0x31,0x26,0xff,0x7f,0x75,16,0x95,2,0x81,2,
    9,0x38,0x15,0x81,0x25,127,0x75,8,0x95,1,0x81,6,0xc0,0xc0};
  HidLayout m;
  PointerSample s;
  for(U i=0;i<sizeof desc;i++)assert(!hidLayout(&m,desc,i));
  assert(hidLayout(&m,desc,sizeof desc)&&m.bytes==7&&m.id==7);
  B report[]={7,3,0,0x40,0xff,0x7f,0xff};
  assert(!hidSample(&m,report,6,&s));
  assert(hidSample(&m,report,7,&s));
  assert(s.buttons==3&&s.absolute&&s.x==640&&s.y==799&&s.wheel==1);
  report[0]=6;
  assert(!hidSample(&m,report,7,&s));
  desc[3]=6; // keyboard
  assert(!hidLayout(&m,desc,sizeof desc));
  desc[3]=2;
  for(U i=0;i<sizeof desc;i++){
    B saved=desc[i];
    for(int v=0;v<=255;v++){
      desc[i]=v;
      if(hidLayout(&m,desc,sizeof desc)){
        assert(m.bytes<=8);
        B packet[8]={m.id};
        assert(hidSample(&m,packet,m.bytes,&s));
      }
    }
    desc[i]=saved;
  }
  puts("PASS HID descriptor, report ID, absolute axes, wheel, truncation and byte mutations");
}
int main(void){
  testReports();
  Fn svc[44]={[9]=release,[19]=lookup,[35]=openDevice,[36]=closeDevice,[39]=list};
  services=svc;
  for(int i=0;i<6;i++){
    dev[i].io=(HidIo){.control=control,.interface=interface,.endpoint=endpoint,.async=async};
    dev[i].desc=(HidInterface){9,4,i,0,2,3,1,i==1?2:1,0};
    dev[i].ep[0]=(HidEndpoint){7,5,0x02,3,8,10};
    dev[i].ep[1]=(HidEndpoint){7,5,0x81,3,i==1?4:8,10};
    dev[i].present=1;dev[i].protocol=1;
  }
  dev[2].busy=1;dev[3].desc.kind=8;dev[4].ep[1].packet=4;dev[5].fail=1;
  usbHidInit(agent);
  assert(freed==1 && usbHidKeyboards==1 && usbHidMice==1);
  for(int i=2;i<6;i++)assert(!dev[i].owned&&(i==5||!dev[i].requests));
  dev[5].fail=2;usbHidRescan();
  assert(!dev[5].owned && usbHidKeyboards==1 && dev[0].requests==1);
  assert(dev[5].protocol==1 && dev[5].restores==1);
  dev[5].fail=3;usbHidRescan();
  assert(!dev[5].owned && dev[5].requests==2 && dev[5].restores==1);
  check(4,30);check(29,44);check(30,2);check(39,11);check(40,28);check(41,1);
  check(42,14);check(43,15);check(44,57);check(49,43);check(56,53);
  for(int f=0;f<12;f++)check(58+f,f<10?59+f:77+f);
  check(80,75);check(82,72);check(88,28);
  num=0;kbd(2,4,0);assert(!num);assert(usbHidPoll()&&num==4&&make[0]==42&&make[1]==30&&make[3]==170);
  kbd(2,4,4);kbd(0,1,1);kbd(2,4,0);assert(!usbHidPoll()&&num==4);
  kbd(0,0,0);kbd(0x10,6,0);assert(usbHidPoll()&&num==8&&make[4]==29&&make[5]==46&&make[7]==157);
  kbd(0,4,5);assert(usbHidPoll()&&num==12&&make[8]==30&&make[10]==48);
  kbd(0,57,0);kbd(0,4,0);assert(usbHidPoll()&&num==16&&make[12]==42);
  kbd(0,57,0);kbd(0,0,0);assert(!usbHidPoll());
  num=0;kbd(8,0,0);kbd(0,0,0);
  assert(usbHidPoll()&&num==2&&make[0]==91&&make[1]==219);
  num=0;kbd(8,0,0);kbd(8,7,0);kbd(0,0,0);
  assert(usbHidPoll()&&num==4&&make[0]==91&&make[1]==32&&make[3]==219);
  num=0;kbd(0x20,0,0);kbd(0x60,0,0);kbd(0x60,0,0);kbd(0,0,0);
  assert(usbHidPoll()&&num==4&&make[0]==42&&make[1]==56&&make[2]==184&&make[3]==170);
  num=0;kbd(0x10,76,0);kbd(0x10,76,0);
  assert(usbHidPoll()&&num==2&&make[0]==29&&make[1]==83);
  kbd(0,76,0);kbd(0,0,0);
  assert(!usbHidPoll()&&num==4&&make[2]==211&&make[3]==157);
  B shortReport[]={1,8};submit(1,shortReport,2,0);submit(0,shortReport,2,0);assert(!usbHidPoll());
  ptr(1,10,-12);assert(!move);assert(usbHidPoll()&&mx==10&&my==-12&&held==1);
  submit(1,0,0,0x10);assert(!usbHidPoll()&&held==1);
  for(int i=0;i<40;i++)ptr(1,1,0);
  assert(usbHidPoll()&&!held);
  ptr(2,-4,5);assert(usbHidPoll()&&held==2&&mx==6&&my==-7);
  Callback old=dev[1].callback;void *oldCtx=dev[1].ctx;
  submit(1,0,0,2);assert(usbHidPoll()&&!held&&!usbHidMice&&dev[1].cancel==1);
  assert(dev[1].restores==1 && dev[1].protocol==1);
  usbHidRescan();assert(usbHidMice==1);
  B stale[]={1,5,5};old(stale,3,oldCtx,0);assert(!usbHidPoll()&&mx==6);
  dev[1].present=0;submit(1,0,0,2);usbHidPoll();
  assert(!usbHidMice && dev[1].cancel==1 && dev[1].restores==1);
  usbHidRescan();assert(!usbHidMice && dev[1].cancel==1);
  dev[1].present=1;for(int i=0;i<=200;i++)usbHidPoll();
  assert(usbHidMice==1);
  for(int i=0;i<6;i++)dev[i].present=0;
  usbHidRescan();assert(!usbHidKeyboards&&!usbHidMice);
  assert(!pcInputPoll());pcInputInit((L[16]){0});
  puts("PASS HID claim, boot requests, keyboard, modifiers, rollover, mouse, callback isolation, disconnect and rescan");
}
