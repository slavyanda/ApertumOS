// QEMU tablet, interrupt IN. Never claim an interface owned by firmware.
#include "tablet.h"
#if CONFIG_APRT_DRV_TABLET
static const struct {unsigned short vendor,product; B kind,subclass,protocol;} aprMatch[]={
 {0x0627,0x0001,3,0,0}
};
static struct {
 void *handle;HidIo *io;U serial,active,head,tail,error;
 B buf[64][6],ep;int buttons;
} tab;
#define LOAD(f) __atomic_load_n(&tab.f,__ATOMIC_ACQUIRE)
#define SAVE(f,v) __atomic_store_n(&tab.f,(v),__ATOMIC_RELEASE)
static L aprIRQ(void *ptr,L size,void *cookie,U status){
 if(!LOAD(active)||LOAD(active)!=(U)(L)cookie)return 0;
 if(status){if(status&~0x50u)SAVE(error,1);return 0;}
 if(!ptr||size!=6)return 0;
 U h=LOAD(head);
 if(h-LOAD(tail)>=64){SAVE(error,1);return 0;}
 memcpy(tab.buf[h%64],ptr,6);SAVE(head,h+1);return 0;
}
static void aprAttach(void *handle){
 HidIo *io=0;B desc[18]={0};HidInterface d={0};HidEndpoint ep={0};
 if(services[19](handle,hidGuid,&io)||!io||!io->device||!io->interface||!io->endpoint||
    !io->async||io->device(io,desc)||io->interface(io,&d)||
    desc[0]!=18||desc[1]!=1||d.length!=9||d.type!=4||d.endpoints!=1||
    desc[8]+256*desc[9]!=aprMatch[0].vendor||desc[10]+256*desc[11]!=aprMatch[0].product||
    d.kind!=aprMatch[0].kind||d.subclass!=aprMatch[0].subclass||d.protocol!=aprMatch[0].protocol||
    io->endpoint(io,0,&ep)||ep.type!=5||ep.length<7||ep.address!=129||
    (ep.attributes&3)!=3||ep.packet!=8||!ep.interval)return;
 if(services[35](handle,hidGuid,&io,hidImage,handle,0x10u))return;
 tab.io=io;tab.handle=handle;tab.ep=ep.address;
 SAVE(head,0);SAVE(tail,0);SAVE(error,0);
 if(!++tab.serial)tab.serial++;
 SAVE(active,tab.serial);
 if(io->async(io,ep.address,1,(L)ep.interval,(L)ep.packet,aprIRQ,(void*)(L)tab.serial)){
   SAVE(active,0);services[36](handle,hidGuid,hidImage,handle);tab.handle=0;
 }
}
static int aprPoll(void){
 static unsigned countdown;
 int dirty=0;
 if(!services||!services[39]||!services[9]||!services[19]||!services[35]||!services[36]||!hidImage)return 0;
 if(!countdown||LOAD(error)){
  countdown=100;
  if(tab.handle){
   int live=hidCurrent(tab.handle,tab.io);
   if(!live||LOAD(error)){
    SAVE(active,0);
    if(live)tab.io->async(tab.io,tab.ep,0,0ULL,0ULL,(void*)0,(void*)0);
    services[36](tab.handle,hidGuid,hidImage,tab.handle);
    tab.handle=0;SAVE(error,0);
    if(tab.buttons){mouse(0,0,0);tab.buttons=0;dirty=1;}
   }
  }
  if(!tab.handle){
   L n=0;void **list=0;
   if(!services[39]((void*)2,hidGuid,0,&n,&list)&&list){
    for(L j=0;j<n&&!tab.handle;j++)aprAttach(list[j]);
    services[9](list);
   }
  }
 }
 countdown--;
 tabletState=tab.handle!=0;
 for(int i=0;tab.handle&&i<16;i++){
  U t=LOAD(tail);if(t==LOAD(head))break;
  AprPoint pt;int ok=aprDecode(tab.buf[t%64],6,W,H,&pt);
  SAVE(tail,t+1);
  if(!ok||pcMouseKeys)continue;
  mx=pt.x;my=pt.y;tab.buttons=pt.buttons;
  mouse(0,0,pt.buttons);dirty=1;
  if(pt.wheel&&!lock&&!dialog&&!popup&&!menu&&!held){
   int dir=pt.wheel>0?-1:1;
   if(front()==FILES&&!form&&pkgView<0){selection+=dir;listDir();}
   if(front()==TERM)scrollRows=clamp(scrollRows-3*dir,0,LOG_ROWS-10);
  }
 }
 return dirty;
}
#undef LOAD
#undef SAVE
static int aprInput(void){int e=pcInputPoll();return e|aprPoll();}
#define pcInputPoll() aprInput()
#endif
