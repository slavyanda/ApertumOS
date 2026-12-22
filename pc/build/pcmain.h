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
#ifdef PC_SETUP
 if(!pcMenu())return 0;
#else
 if(!pcMount(pcDevice)){
  SAY("ApertumOS: cannot open a valid writable EFI\\BOOT\\AFS3.DAT.\r\n"
      "Check the installation and volume. Press any key to return.\r\n");
  key16();return 0;
 }
#endif
 if(!displayInit(services,table)){
  SAY("ApertumOS needs a GOP framebuffer, 1024 x 720 or larger.\r\nPress any key to exit.\r\n");
  pcClose(pcData);key16();return 0;
 }
 if(console[8])console[8](console,0);
 L len=sizeof map,keyMap,step;U ver;
 if(services[7]&&!services[7](&len,map,&keyMap,&step,&ver)&&step>=40&&len<=sizeof map){
  for(L off=0;off+40<=len;off+=step) if(dword(map+off)==7)ram+=qword(map+off+24);
 }
 pcInputInit(table);pcRefreshTime();init();usbHidInit(image);
 int dirty=1,last=-1;
 for(;;){
  int events=pcInputPoll();
  events |= usbHidPoll();
  if(events){syncVolume();dirty=1;}
  if(!(runtimeClock%20))pcRefreshTime();
  runtimeClock++;
  if(schedule() || animate())dirty=1;
  int sec=rtc(0);
  if(last!=sec||dirty){
   draw(rtc(4),rtc(2),sec,0);
   dirty=0;last=sec;
  }
  services[31]((void*)10000);
 }
}
