// Expose the upstream installer and keep file creation and validation unchanged.
#define pcMenu pcUpstreamMenu
#include "legacy_pcsetup.h"
#undef pcMenu
#ifdef PC_SETUP
static int pcMenu(void){
 for(;;){
  SAY("\r\n  ApertumOS Horizon   /   0.7.9 Unix Preview   /   UEFI x64\r\n"
      "  ---------------------------------------------------------\r\n"
      "  Enter / B    Open the installed APERTUM data volume\r\n"
      "  I            Install to an empty APERTUM FAT32 volume\r\n\r\n"
      "  1            Live desktop (RAM only, unsaved on power off)\r\n"
      "  4            Live desktop in safe graphics mode (RAM only)\r\n"
      "  P            Power off        Q    Exit to firmware\r\n\r\n"
      "  Press one key: ");
  int k=key16();SAY("\r\n");
  if(k=='1')return 1;
  if(k=='4'){requestedWidth=1024;safeBoot=1;return 1;}
  if(k=='Q'||k=='q'||!k)return 0;
  if(k=='P'||k=='p'){resetSystem(2,0,0,0);return 0;}
  if(k=='B'||k=='b'||k==13){
   PcInfo v;void *h=pcFind(&v,1);
   if(h&&pcMount(h))return 1;
   SAY("No unique writable APERTUM volume with valid AFS3.DAT.\r\n"
       "Check the disk or choose I to install. Live requires 1 or 4.\r\n");
  }
  if(k=='I'||k=='i')pcInstall();
 }
}
#endif
