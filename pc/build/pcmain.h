// Firmware-hosted Horizon. Stay in Boot Services to keep firmware drivers for
// input and filesystem access. No device ownership transfer or IRQ setup.
static B pcTime[16] __attribute__((aligned(8)));
static int rtc(int n){
 if(n==0)return pcTime[6]; if(n==2)return pcTime[5]; if(n==4)return pcTime[4];
 if(n==7)return pcTime[3]; if(n==8)return pcTime[2];
 return n==9?(pcTime[0]+256*pcTime[1])%100:0;
}
void machinePower(int off){
 if(pcData)pcData->flush(pcData);
 resetSystem(off?2:0,0,0,0);
}
#include "desktop.h"
#include "pcinput.h"
#include "usb_hid.h"
#ifdef PC_SETUP
#include "bootpicker.h"
#include "boot_pointer.h"
// The picker can exit to firmware, so keep USB transfers synchronous here.
// No callback can outlive the EFI application on a Q/Esc exit.
static int pcBootPoll(BootPointer *cursor,int count,int *selected){
  int action=bootPoll(cursor,services,count,selected);
  if(action)return action;
  static int pressed[HID_MAX];
  for(int i=0;i<HID_MAX;i++){
    HidPort *p=hidPorts+i;
    if(!p->handle||!hidCurrent(p->handle,p->io))continue;
    B data[64]={0};
    L size=sizeof data;
    U status=0;
    PointerSample sample;
    if(p->io->sync(p->io,p->ep,data,&size,1u,&status)||status||
       size>sizeof data||!hidSample(&p->layout,data,size,&sample))continue;
    int wasDown=p->buttons&1;
    p->buttons=sample.buttons;
    action=bootSample(cursor,count,selected,&pressed[i],wasDown,sample);
    if(action)return action;
  }
  return PICK_IDLE;
}
static int pcMenu(int graphics, void *table) {
  BootPointer cursor = bootPointerInit(table);
  static const BootChoice choices[] = {
    {'1', BOOT_USB, "Live desktop", "Try Horizon without saving changes"},
    {'4', BOOT_SHIELD, "Safe graphics", "Start Live with 1024 x 768 preferred"},
    {'I', BOOT_INSTALL, "Install", "Install Horizon to a dedicated APERTUM volume"},
    {'B', BOOT_DRIVE, "Boot disk", "Start Horizon with data on the APERTUM volume"},
    {'P', BOOT_POWER, "Power off", "Shut down this computer"},
    {'Q', BOOT_EXIT, "Exit", "Return to the firmware boot manager"},
  };
  enum { COUNT_CHOICES = sizeof choices / sizeof *choices };
  int graphical = graphics, full = 1, selected = 0;
  const char *status = 0;
  for (;;) {
    if (graphical) {
      bootPicker(choices, COUNT_CHOICES, selected, "HORIZON  /  PC USB", status, 0, full);
      if (cursor.visible) pointerFrame();
      full = 0;
    } else {
      SAY("\r\nApertumOS Horizon  /  PC USB\r\n"
          "1  Live desktop       4  Safe graphics    I  Install\r\n"
          "B  Boot APERTUM disk  P  Power off        Q  Exit to firmware\r\n");
      if (graphics)
        SAY("Esc: return to the graphical picker\r\n");
    }
    int k;
    do {
      k = pollBootKey();
      if (graphical && k < 0) {
        int action = pcBootPoll(&cursor, COUNT_CHOICES, &selected);
        if (action == PICK_SELECT) k = '\r';
        if (action == PICK_MOVE) break;
      }
      if (k < 0)
        services[31]((void *)10000);
    } while (k < 0);
    if (k < 0) continue;
    status = 0;
    if (graphical && bootMove(k - 0x10000, &selected, COUNT_CHOICES))
      continue;
    if (k == 27 || k == 0x10017) {
      if (!graphical && graphics) {
        graphical = full = 1;
        continue;
      }
      return 0;
    }
    if (k >= 'a' && k <= 'z')
      k -= 'a' - 'A';
    if (k == '\r')
      k = graphical ? choices[selected].key : '1';
    switch (k) {
    case '1':
      return 1;
    case '4':
      requestedWidth = 1024;
      safeBoot = 1;
      return 1;
    case 'Q':
      return 0;
    case 'P':
      resetSystem(2,0,0,0);
      return 0;
    case 'B': {
      PcInfo v;
      void *h = pcFind(&v,1);
      if (h && pcMount(h))
        return 1;
      if (graphical) {
        selected = 3;
        status = "No valid writable APERTUM volume found";
      } else
        SAY("No unique writable APERTUM volume with valid AFS3.DAT.\r\n");
      break;
    }
    case 'I':
      if (graphical)
        console[6](console);
      pcInstall();
      graphical = displayValid = 0;
      break;
    }
  }
}
#endif
#include "usb_files.h"
static void pcRefreshTime(void){
 B result[16] __attribute__((aligned(8)));
 if(pcRT[3]&&!pcRT[3](result,0)) memcpy(pcTime,result,16);
}
L boot(void *image, void *table){
 B *t=table;
 console=*(Fn **)(t+64);keys=*(Fn **)(t+48);services=*(Fn **)(t+96);
 pcRT=*(Fn **)(t+88);
 if(!console||!keys||!services||!pcRT)return 0x8000000000000003ULL;
 resetSystem=(Reset)pcRT[13];
 PcLoaded *src=0;
 if(!services[19](image,pcLoadedID,&src)&&src)pcDevice=src->device;
 if(services[32])services[32](0,0ULL,0ULL,0);
 if(console[6])console[6](console);
 int graphics;
#ifdef PC_SETUP
 graphics=displayInit(services,table);
 hidPicker=1;
 if(graphics)usbHidInit(image);
 int launch=pcMenu(graphics,table);
 for(int i=0;i<HID_MAX;i++)
   if(hidPorts[i].handle){
     hidPorts[i].buttons=0;
     hidDetach(hidPorts+i,1);
   }
 hidPicker=0;
 if(!launch){
  if(graphics)services[9](buf[0]);
  if(console[6])console[6](console);
  return 0;
 }
 graphics=displayBootMode(services,table,graphics);
#else
 if(!pcMount(pcDevice)){
  SAY("ApertumOS: cannot open a valid writable EFI\\BOOT\\AFS3.DAT.\r\n"
      "Check the installation and volume. Press any key to return.\r\n");
   key16();return 0;
  }
 graphics=displayInit(services,table);
#endif
 if(!graphics){
  SAY("ApertumOS needs a GOP framebuffer, 1024 x 720 or larger.\r\nPress any key to exit.\r\n");
  pcClose(pcData);key16();return 0;
 }
 if(console[8])console[8](console,0);
 displayValid=0;
 L len=sizeof map,keyMap,step;U ver;
 if(services[7]&&!services[7](&len,map,&keyMap,&step,&ver)&&step>=40&&len<=sizeof map){
  for(L off=0;off+40<=len;off+=step) if(dword(map+off)==7)ram+=qword(map+off+24);
 }
 pcInputInit(table);pcRefreshTime();init();usbHidInit(image);
 int dirty=1,last=-1;
 for(;;){
  int ox=mx,oy=my;
  int events=pcInputPoll();
  events |= usbHidPoll();
  events |= repeatDelete();
  if(events & PC_ACTION){syncVolume();dirty=1;}
  int moved=mx!=ox || my!=oy;
  if(moved && !held && !lock)
    dirty |= hoverChanged(ox,oy) || (front()==PAINT && hit(canvasX,canvasY,CW,CH));
  if(!(runtimeClock%20))pcRefreshTime();
  runtimeClock++;
  dirty |= fileScrollTick();
  dirty |= schedule();
  dirty |= animate();
  int sec=rtc(0);
  if(last!=sec||dirty){
   draw(rtc(4),rtc(2),sec,0);
   dirty=0;last=sec;
  }else if(moved && !lock)pointerFrame();
  services[31]((void*)10000);
 }
}
