// QEMU HID tablet, PIIX3 UHCI (i440fx) only. No USB hubs, hotplug or disks.
// OVMF must have identified a single 0627:0001 full-speed HID interface.
// Leave all other topologies untouched. PS/2 input remains available.
static int tabletEligible;
static void tabletProbe(Fn *bs) {
  U guid[]={0x2b2f68d6,0x44cf0cd2,0xa2bb8b8e,0x755b1b0b}; // EFI_USB_IO_PROTOCOL
  void **handles=0;
  L count=0;
  if (safeBoot || bs[39]((void *)2,guid,0,&count,&handles) || !handles) return;
  if (count==1) {
    Fn *io=0;
    B d[32]={0},iface[32]={0},ep[32]={0};
    // USB_IO getters read the descriptors already cached by the firmware.
    if (!bs[19](handles[0],guid,(void **)&io) && io && !io[6](io,d) &&
        d[7]==8 && d[8]==0x27 && d[9]==6 && d[10]==1 && !d[11] &&
        !io[8](io,iface) && iface[4]==1 && iface[5]==3 && !iface[6] && !iface[7] &&
        !io[9](io,0,ep) && ep[2]==0x81 && ep[3]==3 && ep[4]==8 && !ep[5])
      tabletEligible=1;
  }
  bs[9](handles);
}

static U tabPort, tabToggle;
static volatile U tabFrames[1024] __attribute__((aligned(4096)));
static volatile U tabTd[4] __attribute__((aligned(16)));
static volatile U tabQ[4] __attribute__((aligned(16)));
static volatile B tabBuf[16] __attribute__((aligned(16)));
static unsigned short tabRead(U port) {
  unsigned short val;
  asm volatile("inw %%dx,%%ax":"=a"(val):"d"(tabBase+port):"memory");
  return val;
}
static void tabOut(U port,U x) {
  asm volatile("outw %%ax,%%dx"::"a"(x),"d"(port):"memory");
}
static void tabWrite(U port, U x) {tabOut(tabBase+port,x);}
static int tabWait(U count) {
  // 100 Hz PIT. A missing timer must not hang startup.
  L start=ticks;
  for (U i=0;i<1000000 && ticks-start<count;i++) in(100);
  return ticks-start>=count;
}
static void tabSubmit(U pid,U address,U ep,U toggle,U n) {
  tabQ[1]=1;
  tabTd[0]=1;
  tabTd[1]=(1u<<23)|(3u<<27); // active, three retries
  tabTd[2]=pid|(address<<8)|(ep<<15)|(toggle<<19)|(((n-1)&2047)<<21);
  tabTd[3]=(U)(L)tabBuf;
  asm volatile("sfence":::"memory");
  tabQ[1]=(U)(L)tabTd;
}
static int tabDone(U bytes) {
  for (int i=0;i<15;i++) {
    U st=tabTd[1];
    if (!(st&(1u<<23))) return !(st&0x760000) && ((st+1)&2047)==bytes;
    if (!tabWait(1)) break;
  }
  return 0;
}
static int tabSet(U addr,U request,U value) {
  for (int i=0;i<8;i++) tabBuf[i]=0;
  tabBuf[1]=request;
  tabBuf[2]=value;
  tabSubmit(0x2d,addr,0,0,8); // SETUP, DATA0
  if (!tabDone(8)) return 0;
  tabSubmit(0x69,addr,0,1,0); // Status IN, DATA1
  return tabDone(0);
}
static void tabletStop(void) {
  tabWrite(0,0);
  tabBase=0;
}
static void tabNext(void) { tabSubmit(0x69,1,1,tabToggle,8); }
static void tabletInit(void) {
  if (!tabletEligible || (L)(tabFrames+1024)>0xffffffff || (L)(tabTd+4)>0xffffffff ||
      (L)(tabQ+4)>0xffffffff || (L)(tabBuf+16)>0xffffffff) return;
  U device=0;
  for (U i=0;i<256;i++) {
    U p=0x80000000u|(i<<8);
    if (pciRead(p)!=0x70208086) continue;
    if (device) return;
    device=p;
  }
  if (!device) return;
  U bar=pciRead(device+32);
  if (!(bar&1) || bar<33 || bar>=0x10000) return;
  tabBase=bar&~31u;
  U a=tabRead(16),b=tabRead(18);
  if ((a&1)==(b&1) || ((a|b)&0x100)) { tabBase=0; return; }
  tabPort=(a&1)?16:18;
  tabOut(0xcfc,pciRead(device+4)|5); // PCI I/O and bus-master enable
  tabWrite(4,0); // poll only
  tabWrite(0,2);
  if (!tabWait(2)) goto failed;
  tabWrite(0,0);
  tabQ[0]=tabQ[1]=1;
  for (U i=0;i<1024;i++) tabFrames[i]=(U)(L)tabQ|2;
  asm volatile("outl %%eax,%%dx"::"a"((U)(L)tabFrames),"d"(tabBase+8):"memory");
  tabWrite(6,0);
  tabWrite(2,0x3f);
  tabWrite(tabPort,512);
  if (!tabWait(6)) goto failed;
  tabWrite(tabPort,0);
  if (!tabWait(2)) goto failed;
  tabWrite(tabPort,4);
  if (!tabWait(1) || (tabRead(tabPort)&5)!=5) goto failed;
  tabWrite(0,0xc1);
  if (!tabWait(1) || !tabSet(0,5,1) || !tabSet(1,9,1)) goto failed;
  tabNext();
  return;
failed:
  tabletStop();
}
static void tabletPoll(int *dirty,int *commit) {
  if (!tabBase) return;
  U st=tabTd[1];
  if (st&(1u<<23)) return;
  if ((st&0x760000) || (st&2047)!=5) {
    tabletStop();
    if (held) {mouse(0,0,0); *dirty=*commit=1;}
    return;
  }
  asm volatile("lfence":::"memory");
  int buttons=tabBuf[0]&3;
  int x=((tabBuf[1]|(tabBuf[2]<<8))*(W-1)+16383)/32767;
  int y=((tabBuf[3]|(tabBuf[4]<<8))*(H-1)+16383)/32767;
  int wheel=-(signed char)tabBuf[5];
  tabToggle^=1;
  tabNext();
  *commit|=held!=buttons;
  // Absolute coordinates already include host pointer acceleration.
  int savedSpeed=speed;
  speed=1;
  mouse(x-mx,y-my,buttons);
  speed=savedSpeed;
  if (wheel) mouseWheel(wheel);
  *dirty|=buttons || wheel || *commit;
}
