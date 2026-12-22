#include <assert.h>
#include <string.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
typedef L (*Fn)(void *,...);
typedef struct { Fn device,interface,endpoint,async; } HidIo;
typedef struct { B length,type,number,alternate,endpoints,kind,subclass,protocol,name; } HidInterface;
typedef struct { B length,type,address,attributes;unsigned short packet; B interval; } HidEndpoint;
static Fn firmware[45], *services=firmware;
static void *hidImage=firmware;
static U hidGuid[4];
static int mx,my,W=1280,H=800,held,lock,dialog,popup,menu,form,pcMouseKeys,selection;
static int pkgView=-1,scrollRows,tabletState,calls,present=1,closes;
enum {FILES,TERM,LOG_ROWS=80};
static void mouse(int x,int y,int b){(void)x;(void)y;calls++;held=b;}
static int front(void){return FILES;}
static void listDir(void){}
static int pcInputPoll(void){return 0;}
static int clamp(int x,int a,int b){return x<a?a:x>b?b:x;}
static int hidCurrent(void *h,HidIo *io){(void)h;(void)io;return present;}
static L unused(void *p,...){(void)p;return 1;}
static L release(void *p,...){(void)p;closes++;return 0;}
#define CONFIG_APRT_DRV_TABLET 1
#include "../driver.h"
int main(void){
 for(int i=0;i<45;i++)firmware[i]=unused;
 firmware[36]=release;
 assert(!pcInputPoll()&&!tab.handle);
 HidIo io={0};tab.handle=&io;tab.io=&io;tab.active=10;
 B report[]={1,255,127,0,0,0};
 aprIRQ(report,6,(void*)9,0);
 aprIRQ(report,4,(void*)10,0);
 aprIRQ(report,6,(void*)10,0x10);
 assert(!pcInputPoll()&&!calls);
 aprIRQ(report,6,(void*)10,0);
 assert(pcInputPoll()&&calls==1&&mx==1279&&my==0&&held==1);
 report[0]=0;report[5]=255;aprIRQ(report,6,(void*)10,0);
 assert(pcInputPoll()&&!held&&selection==1);
 report[0]=1;aprIRQ(report,6,(void*)10,0);assert(pcInputPoll()&&held);
 present=0;
 for(int i=0;i<65;i++)aprIRQ(report,6,(void*)10,0);
 assert(tab.error&&pcInputPoll()&&!held&&!tab.handle&&closes==1);
 aprIRQ(report,6,(void*)10,0);
 assert(!pcInputPoll()&&!tabletState);
}
