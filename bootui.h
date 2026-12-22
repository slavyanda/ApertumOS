// ApertumOS UEFI boot manager. Platform firmware is supplied by the machine.
static int pollBootKey(void){
 unsigned short k[2]={0,0};
 if(keys[1](keys,k))return -1;
 return k[1]?k[1]:0x10000+k[0];
}
static void bootMenu(void *t,Fn *bs){
 console=*(Fn **)((B*)t+64);keys=*(Fn **)((B*)t+48);services=bs;
 if(!console||!keys)return;
 int selected=0,touched=0,ticks=0,redraw=1;
#ifdef APERTUM_SETUP
 // The default UEFI boot watchdog resets a slow, full-disk scan at 5 min.
 // This boot manager owns the console until shutdown or ExitBootServices.
 if(services[32]((void*)0,(L)0,(L)0,(void*)0))
   SAY("Warning: cannot disable UEFI boot timeout.\r\n");
 const int count=6;
#else
 const int count=5;
#endif
 unsigned short *labels[]={L"1  Start ApertumOS Unix",L"2  Video 1024 x 768",L"3  Video 1280 x 720",L"4  Safe graphics",L"5  Boot diagnostics",L"I  Install to blank SATA0 or IDE0"};
 for(;;){
  if(redraw){
   console[6](console);
   SAY("ApertumOS Boot Manager   /   0.7.0.3-prev\r\nUEFI x86-64\r\n\r\n");
   for(int i=0;i<count;i++){
    say16(selected==i?L"> ":L"  ");say16(labels[i]);SAY("\r\n");
   }
   SAY("\r\nArrows: select   Enter: confirm   1-5: select\r\n");
#ifdef APERTUM_SETUP
   SAY("I: installer   Live changes are temporary.\r\n");
#else
   if(!touched)SAY("Default starts automatically. Press a key for options.\r\n");
#endif
   redraw=0;
  }
  int c=pollBootKey();
  if(c<0){
#ifndef APERTUM_SETUP
   if(!touched && ++ticks>=30)return;
#endif
   bs[31]((void*)100000);continue;
  }
  touched=1;
  if(c==0x10001)selected=(selected+count-1)%count;
  else if(c==0x10002)selected=(selected+1)%count;
  else if(c>='1'&&c<='5')selected=c-'1';
#ifdef APERTUM_SETUP
  else if(c=='i'||c=='I'){installDisk();SAY("Press any key for menu.");key16();redraw=1;continue;}
#endif
  else if(c==13){
   if(selected<=3){
    requestedWidth=selected==1||selected==3?1024:selected==2?1280:0;
    safeBoot=selected==3;return;
   }
   if(selected==4){
    console[6](console);
    SAY("ApertumOS boot diagnostics\r\nUEFI boot services available.\r\nGraphics and disk checks run during startup.\r\nPress Enter to return.\r\n");
    while(key16()!=13){} redraw=1;continue;
   }
#ifdef APERTUM_SETUP
   if(selected==5){installDisk();SAY("Press any key for menu.");key16();redraw=1;continue;}
#endif
  }
  else if(c==27)selected=0;
  else if(c==' '){redraw=1;continue;}
  else continue;
  redraw=1;
 }
}
