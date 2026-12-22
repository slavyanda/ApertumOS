// USB HID boot subclass via EFI_USB_IO_PROTOCOL (UEFI USB Support, HID 1.11 B).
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
enum { HID_MAX=8, HID_RING=32, HID_KBD=1, HID_MOUSE=2 };
typedef struct {
  void *handle;
  HidIo *io;
  U token, head, tail, failed, overflow;
  B kind, ep, buttons, caps, intf, previous, down[6], queue[HID_RING][8];
} HidPort;
static HidPort hidPorts[HID_MAX];
static U hidGuid[]={0x2b2f68d6,0x44cf0cd2,0xa2bb8b8e,0x755b1b0b};
static void *hidImage;
static int usbHidKeyboards,usbHidMice;
static U hidSerial;
static int hidPolling,hidRescanPending;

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
  U size=p->kind==HID_KBD?8:3;
  if(!data || bytes<size || bytes>64)return 0;
  U h=HID_GET(p->head);
  if(h-HID_GET(p->tail)>=HID_RING){HID_PUT(p->overflow,1);return 0;}
  memcpy(p->queue[h%HID_RING],data,size);
  HID_PUT(p->head,h+1);
  return 0;
}

// Convert usages to the PC input path so F7, Ctrl combinations, keyboard
// mouse mode and the existing editor layouts all use the same dispatch.
static int hidPress(HidPort *p,B code,B mods) {
  static const B plain[]="abcdefghijklmnopqrstuvwxyz1234567890\r\033\b\t -=[]\\#;'\x60,./";
  static const B upper[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\r\033\b\t _+{}|~:\"~<>?";
  static const B nav[]={7,5,9,8,6,10,3,4,2,1};
  U shift=!!(mods&0x22);
  if(code==0x39){p->caps^=1;return 0;}
  if(code>=4 && code<=29 && !(mods&0xdd))shift^=p->caps;
  PcKeyData event={0};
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
static int hidKeyboard(HidPort *p,const B *r) {
  // Preserve prior held keys across ErrorRollOver, POSTFail, ErrorUndefined.
  for(int i=2;i<8;i++)if(r[i] && r[i]<=3)return 0;
  int changed=0;
  for(int i=2;i<8;i++)if(r[i]){
    int seen=0;
    for(int j=0;j<6;j++)seen|=p->down[j]==r[i];
    for(int j=2;j<i;j++)seen|=r[j]==r[i];
    if(!seen)changed|=hidPress(p,r[i],r[0]);
  }
  memcpy(p->down,r+2,6);
  return changed;
}
static int hidMove(HidPort *p,int dx,int dy,B buttons) {
  if(pcMouseKeys){p->buttons=0;return 0;}
  B changed=p->buttons^buttons;
  p->buttons=buttons;
  if(!dx&&!dy&&!changed)return 0;
  int state=0;
  for(int i=0;i<HID_MAX;i++)state|=hidPorts[i].buttons;
  mouse(dx,dy,state);
  return 1;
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
  if(p->previous==1)hidProtocol(p->handle,p->io,p->intf,&p->previous,0);
}
static int hidDetach(HidPort *p,int present) {
  HID_PUT(p->token,0);
  int dirty=hidMove(p,0,0,0);
  if(present && hidCurrent(p->handle,p->io)){
    p->io->async(p->io,p->ep,0,0ULL,0ULL,(void*)0,(void*)0);
    hidRestore(p);
  }
  services[36](p->handle,hidGuid,hidImage,p->handle);
  if(p->kind==HID_KBD)usbHidKeyboards--;else usbHidMice--;
  memset(p,0,sizeof *p);
  return dirty;
}
static void hidAttach(HidPort *p,void *h) {
  HidIo *io=0;
  // EFI_OPEN_PROTOCOL_BY_DRIVER without EXCLUSIVE rejects managed devices.
  if(services[35](h,hidGuid,&io,hidImage,h,0x10u))return;
  HidInterface d={0};
  if(!io || !io->interface || !io->endpoint || !io->control || !io->async ||
     io->interface(io,&d) || d.type!=4 || d.length!=9 || d.kind!=3 ||
     d.subclass!=1 || (d.protocol!=HID_KBD && d.protocol!=HID_MOUSE) ||
     d.endpoints>30)goto reject;
  for(U i=0;i<d.endpoints;i++){
    HidEndpoint ep={0};
    if(!hidCurrent(h,io))goto reject;
    if(io->endpoint(io,i,&ep) || ep.type!=5 || ep.length<7 ||
       ep.address<0x81 || ep.address>0x8f || (ep.attributes&3)!=3 ||
       ep.packet<(d.protocol==HID_KBD?8:3) || ep.packet>64 || !ep.interval)continue;
    B prior=0xff,boot=0;
    if(!hidProtocol(h,io,d.number,&prior,1) || prior>1 ||
       !hidProtocol(h,io,d.number,&boot,0) || !hidCurrent(h,io))goto reject;
    p->handle=h;p->io=io;p->kind=d.protocol;p->ep=ep.address;
    p->intf=d.number;p->previous=prior;
    U token=((++hidSerial&0xffffffu)<<8)|(U)(p-hidPorts+1);
    HID_PUT(p->token,token);
    if(io->async(io,ep.address,1,(L)ep.interval,(L)ep.packet,hidInterrupt,(void*)(L)token)){
      HID_PUT(p->token,0);
      hidRestore(p);
      memset(p,0,sizeof *p);
      goto reject;
    }
    if(d.protocol==HID_KBD)usbHidKeyboards++;else usbHidMice++;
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
      memset(p->down,0,sizeof p->down);
      changed|=hidMove(p,0,0,0);
    }
    for(int n=0;n<8;n++){
      U t=HID_GET(p->tail);
      if(t==HID_GET(p->head))break;
      B r[8];memcpy(r,p->queue[t%HID_RING],8);
      HID_PUT(p->tail,t+1);
      if(p->kind==HID_KBD)changed|=hidKeyboard(p,r);
      else changed|=hidMove(p,(signed char)r[1],(signed char)r[2],r[0]&3);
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
