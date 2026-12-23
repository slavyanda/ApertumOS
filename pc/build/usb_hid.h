// USB HID via EFI_USB_IO_PROTOCOL (UEFI USB Support, HID 1.11 B).
// Boot Services own the host controller. Never disconnect a firmware driver.
// Async callbacks only queue reports; interpretation stays in the main loop.
typedef struct {
  B length, type, number, alternate, endpoints, kind, subclass, protocol, name;
} HidInterface;
typedef struct __attribute__((packed)) {
  B length, type, address, attributes;
  unsigned short packet;
  B interval;
} HidEndpoint;
typedef struct {
  B type, request;
  unsigned short value, index, length;
} HidRequest;
typedef struct {
  Fn control, bulk, async, sync, iso, asyncIso, device, config, interface, endpoint;
} HidIo;
_Static_assert(sizeof(HidEndpoint)==7 && sizeof(HidInterface)==9 &&
               sizeof(HidRequest)==8,"USB descriptor size");
#include "hid_pointer.h"
enum { HID_RING=32, HID_KBD=1, HID_MOUSE=2 };
typedef struct {
  void *handle;
  HidIo *io;
  HidLayout layout;
  U token, head, tail, failed, overflow;
  PcChord chord;
  B kind, ep, buttons, caps, deleting, intf, previous, down[6], queue[HID_RING][8];
} HidPort;
static HidPort hidPorts[HID_MAX];
static U hidGuid[]={0x2b2f68d6,0x44cf0cd2,0xa2bb8b8e,0x755b1b0b};
static void *hidImage;
static int usbHidKeyboards,usbHidMice;
static U hidSerial;
static int hidPolling,hidRescanPending,hidPicker;

#define HID_GET(p) __atomic_load_n(&(p),__ATOMIC_ACQUIRE)
#define HID_PUT(p,v) __atomic_store_n(&(p),(v),__ATOMIC_RELEASE)
static L hidInterrupt(void *data,L bytes,void *ctx,U status) {
  U token=(U)(L)ctx, id=token&255;
  if(!id || id>HID_MAX)return 0;
  HidPort *p=hidPorts+id-1;
  if(HID_GET(p->token)!=token)return 0; // cancelled or previous attachment
  if(status){
    if(status&~0x50u)HID_PUT(p->failed,1); // NAK and timeout are idle
    return 0;
  }
  U size=p->kind==HID_KBD?8:p->layout.bytes;
  if(!data || bytes<size || bytes>64)return 0;
  U h=HID_GET(p->head);
  if(h-HID_GET(p->tail)>=HID_RING){HID_PUT(p->overflow,1);return 0;}
  memcpy(p->queue[h%HID_RING],data,size);
  HID_PUT(p->head,h+1);
  return 0;
}

// Convert usages to the PC input path so Ctrl combinations, keyboard
// mouse mode and the existing editor layouts all use the same dispatch.
static int hidPress(HidPort *p,B code,B mods) {
  static const B plain[]="abcdefghijklmnopqrstuvwxyz1234567890\r\033\b\t -=[]\\#;'\x60,./";
  static const B upper[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\r\033\b\t _+{}|~:\"~<>?";
  static const B nav[]={7,5,9,8,6,10,3,4,2,1};
  U shift=!!(mods&0x22);
  if(code==0x39){p->caps^=1;return 0;}
  if(code>=4 && code<=29 && !(mods&0xdd))shift^=p->caps;
  // Preserve Delete edges so the desktop can generate repeat events.
  if (code==76 && !(mods&0xcc) && !pcMouseKeys && !lock) {
    p->deleting=(mods&0x11)?2:1;
    if (p->deleting==2) key(29);
    key(83);
    return 1;
  }
  PcKeyData event={.toggle=0x80|(p->caps?4:0)};
  event.modifiers=0x80000000u|shift|((mods&0x11)?4:0)|
                  ((mods&0x44)?16:0)|((mods&0x88)?64:0);
  if(code>=4 && code<=0x38)event.unicode=(shift?upper:plain)[code-4];
  else if(code>=0x3a && code<=0x45)event.scan=code-0x3a+11;
  else if(code>=0x49 && code<=0x52)event.scan=nav[code-0x49];
  else if(code>=0x54 && code<=0x63)event.unicode="/*-+\r1234567890."[code-0x54];
  else if(code==0x64)event.unicode=shift?'|':'\\';
  else return 0;
  return pcDispatch(&event);
}
static void hidDeleteUp(HidPort *p) {
  if (!p->deleting) return;
  key(211);
  if (p->deleting==2) key(157);
  p->deleting=0;
}
static int hidKeyboard(HidPort *p,const B *r) {
  // Preserve prior held keys across ErrorRollOver, POSTFail, ErrorUndefined.
  for(int i=2;i<8;i++)if(r[i] && r[i]<=3)return 0;
  int any=0,del=0;
  for (int i=2;i<8;i++) {
    any|=r[i]!=0;
    del|=r[i]==76;
  }
  if (!del || (p->deleting==2 && !(r[0]&0x11))) hidDeleteUp(p);
  U mods=!!(r[0]&0x22)|((r[0]&0x11)?4:0)|((r[0]&0x44)?16:0)|((r[0]&0x88)?64:0);
  int changed=pcChord(&p->chord,mods,any);
  for(int i=2;i<8;i++)if(r[i]){
    int seen=0;
    for(int j=0;j<6;j++)seen|=p->down[j]==r[i];
    for(int j=2;j<i;j++)seen|=r[j]==r[i];
    if(!seen)changed|=hidPress(p,r[i],r[0]);
  }
  memcpy(p->down,r+2,6);
  return changed;
}
static int hidMove(HidPort *p,PointerSample s) {
  if(hidPicker || pcMouseKeys || p->kind!=HID_MOUSE)return 0;
  pcHidButtons[p-hidPorts]=s.buttons;
  return pcEmit(s);
}
// UEFI may have removed or replaced this interface between two calls.
// Never dereference a cached USB protocol after that change.
static int hidCurrent(void *handle,HidIo *io) {
  HidIo *live=0;
  return !services[19](handle,hidGuid,&live) && live && live==io;
}
static int hidProtocol(void *h,HidIo *io,B intf,B *value,int get) {
  if(!hidCurrent(h,io))return 0;
  HidRequest req=get ? (HidRequest){0xa1,0x03,0,intf,1}    // GET_PROTOCOL
                     : (HidRequest){0x21,0x0b,*value,intf,0}; // SET_PROTOCOL
  U result=0;
  return !io->control(io,&req,get?0u:2u,100u,get?value:(B*)0,
                      get?1ULL:0ULL,&result) && !result;
}
static void hidRestore(HidPort *p) {
  if(p->previous<=1)hidProtocol(p->handle,p->io,p->intf,&p->previous,0);
}
static int hidDetach(HidPort *p,int present) {
  HID_PUT(p->token,0);
  hidDeleteUp(p);
  int dirty=hidMove(p,(PointerSample){0});
  if(present && hidCurrent(p->handle,p->io)){
    if(!hidPicker)p->io->async(p->io,p->ep,0,0ULL,0ULL,(void*)0,(void*)0);
    hidRestore(p);
  }
  services[36](p->handle,hidGuid,hidImage,p->handle);
  if(p->kind==HID_KBD)usbHidKeyboards--;else usbHidMice--;
  memset(p,0,sizeof *p);
  return dirty;
}
static int hidGetDescriptor(void *h,HidIo *io,B type,B intf,B *data,U length) {
  HidRequest req={type==2?0x80:0x81,6,(unsigned short)(type<<8),intf,length};
  U result=0;
  return hidCurrent(h,io) &&
         !io->control(io,&req,0u,100u,data,(L)length,&result) && !result;
}

// Read exactly wDescriptorLength: some controllers reject short transfers.
// Some devices expose the HID descriptor only inside the configuration.
static U hidReportLength(void *h,HidIo *io,HidInterface *d) {
  B cfg[1024]={0};
  if(hidGetDescriptor(h,io,0x21,d->number,cfg,9) &&
     cfg[0]==9 && cfg[1]==0x21 && cfg[5]==1 && cfg[6]==0x22)
    return cfg[7]+256u*cfg[8];
  if(!hidGetDescriptor(h,io,2,0,cfg,9) || cfg[0]!=9 || cfg[1]!=2)return 0;
  U total=cfg[2]+256u*cfg[3];
  if(total<9 || total>sizeof cfg || !hidGetDescriptor(h,io,2,0,cfg,total))return 0;
  int match=0;
  for(U i=9;i+2<=total;){
    B *p=cfg+i;
    if(p[0]<2 || p[0]>total-i)return 0;
    if(p[1]==4)
      match=p[0]==9 && p[2]==d->number && p[3]==d->alternate && p[5]==3;
    if(match && p[1]==0x21 && p[0]==9 && p[5]==1 && p[6]==0x22)
      return p[7]+256u*p[8];
    i+=p[0];
  }
  return 0;
}

static int hidReadLayout(void *h,HidIo *io,HidInterface *d,HidLayout *layout) {
  B desc[512]={0};
  U n=hidReportLength(h,io,d);
  return n && n<=sizeof desc && hidGetDescriptor(h,io,0x22,d->number,desc,n) &&
         hidLayout(layout,desc,n);
}

static void hidAttach(HidPort *p,void *h) {
  HidIo *io=0;
  // EFI_OPEN_PROTOCOL_BY_DRIVER without EXCLUSIVE rejects managed devices.
  if(services[35](h,hidGuid,&io,hidImage,h,0x10u))return;
  HidInterface d={0};
  if(!io || !io->interface || !io->endpoint || !io->control || (hidPicker?!io->sync:!io->async) ||
     io->interface(io,&d) || d.type!=4 || d.length!=9 || d.kind!=3 ||
     d.endpoints>30)goto reject;
  int bootDevice=d.subclass==1 && (d.protocol==HID_KBD || d.protocol==HID_MOUSE);
  if(!bootDevice && (d.subclass || d.protocol))goto reject;
  int kind=bootDevice?d.protocol:HID_MOUSE;
  if(hidPicker && kind!=HID_MOUSE)goto reject;
  for(U i=0;i<d.endpoints;i++){
    HidEndpoint ep={0};
    if(!hidCurrent(h,io))goto reject;
    if(io->endpoint(io,i,&ep) || ep.type!=5 || ep.length<7 ||
       ep.address<0x81 || ep.address>0x8f || (ep.attributes&3)!=3 ||
       ep.packet<(kind==HID_KBD?8:3) || ep.packet>64 || !ep.interval)continue;
    B prior=0xff;
    HidLayout layout={.bytes=3,.buttons=1,.x=2,.y=3,.width=8};
    if(!bootDevice){
      if(!hidReadLayout(h,io,&d,&layout)||layout.bytes>ep.packet)goto reject;
    }else{
      if(!hidProtocol(h,io,d.number,&prior,1) || prior>1)goto reject;
      HidLayout parsed;
      B protocol=kind==HID_MOUSE && hidReadLayout(h,io,&d,&parsed) && parsed.bytes<=ep.packet;
      if(protocol!=prior && !hidProtocol(h,io,d.number,&protocol,0)){
        if(!protocol)goto reject;
        protocol=0;
        if(!hidProtocol(h,io,d.number,&protocol,0))goto reject;
      }
      if(protocol)layout=parsed;
      if(prior==protocol)prior=0xff; // no protocol change to undo
    }
    if(!hidCurrent(h,io))goto reject;
    p->layout=layout;
    p->handle=h;p->io=io;p->kind=kind;p->ep=ep.address;
    p->intf=d.number;p->previous=prior;
    if(hidPicker){usbHidMice++;return;}
    U token=((++hidSerial&0xffffffu)<<8)|(U)(p-hidPorts+1);
    HID_PUT(p->token,token);
    if(io->async(io,ep.address,1,(L)ep.interval,(L)ep.packet,hidInterrupt,(void*)(L)token)){
      HID_PUT(p->token,0);
      hidRestore(p);
      memset(p,0,sizeof *p);
      goto reject;
    }
    if(kind==HID_KBD)usbHidKeyboards++;else usbHidMice++;
    return;
  }
reject:
  services[36](h,hidGuid,hidImage,h);
}
static void usbHidRescan(void) {
  if(!hidImage || !services || !services[9] || !services[19] ||
      !services[35] || !services[36] || !services[39])return;
  if(hidPolling){hidRescanPending=1;return;}
  void **list=0;L count=0;
  L st=services[39]((void*)2,hidGuid,0,&count,&list);
  if(st==0x800000000000000eULL)count=0;
  else if(st||(!list&&count))return;
  for(int i=0;i<HID_MAX;i++){
    HidPort *p=hidPorts+i;
    if(!p->handle)continue;
    L j=0;
    while(j<count&&list[j]!=p->handle)j++;
    if(j==count || HID_GET(p->failed) || !hidCurrent(p->handle,p->io))
      hidDetach(p,j<count);
  }
  for(L j=0;j<count;j++){
    int match=0;HidPort *slot=0;
    for(int i=0;i<HID_MAX;i++){
      if(!hidPorts[i].handle && !slot)slot=hidPorts+i;
      if(hidPorts[i].handle==list[j])match=1;
    }
    if(slot && !match)hidAttach(slot,list[j]);
  }
  if(list)services[9](list);
}
static void usbHidInit(void *image) {
  hidImage=image;
  usbHidRescan();
}
static int usbHidPoll(void) {
  static U ticks;
  int changed=0;
  hidPolling=1;
  for(int i=0;i<HID_MAX;i++){
    HidPort *p=hidPorts+i;
    if(!p->handle)continue;
    if(HID_GET(p->failed)){changed|=hidDetach(p,1);continue;}
    if(__atomic_exchange_n(&p->overflow,0,__ATOMIC_ACQ_REL)){
      HID_PUT(p->tail,HID_GET(p->head));
      hidDeleteUp(p);
      p->chord=(PcChord){0};
      memset(p->down,0,sizeof p->down);
      changed|=hidMove(p,(PointerSample){0});
    }
    for(int n=0;n<8;n++){
      U t=HID_GET(p->tail);
      if(t==HID_GET(p->head))break;
      B r[8];memcpy(r,p->queue[t%HID_RING],8);
      HID_PUT(p->tail,t+1);
      if(p->kind==HID_KBD)changed|=hidKeyboard(p,r);
      else {
        PointerSample s;
        if(hidSample(&p->layout,r,sizeof r,&s))changed|=hidMove(p,s);
      }
    }
  }
  hidPolling=0;
  if(hidRescanPending || ++ticks>=200){
    ticks=0;hidRescanPending=0;usbHidRescan();
  }
  return changed;
}
#undef HID_GET
#undef HID_PUT
