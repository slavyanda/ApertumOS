// Display settings. A manual boot selection wins over saved preferences.
typedef struct {int w,h; char *label;} ScreenMode;
static ScreenMode resolutions[]={
  {0,0,"Авто"}, {1024,768,"1024 x 768"}, {1280,720,"1280 x 720"},
  {1280,800,"1280 x 800"}, {1600,900,"1600 x 900"}, {1920,1080,"1920 x 1080"}
};
enum { SCREEN_OPTIONS=sizeof resolutions/sizeof resolutions[0] };
static int screenReady(int i) {
  return i>=0 && i<SCREEN_OPTIONS && vgaAvailable(resolutions[i].w,resolutions[i].h);
}
static int setScreen(int i,int remember){
  if(!screenReady(i))return 0;
  int w=resolutions[i].w,h=resolutions[i].h,ow=W,oh=H;
  if((w!=W || h!=H) && !vgaMode(w,h))return 0;
  if(remember){fs.pad[2]=i;fs.pad[3]=0x76;}
  if(ow==W && oh==H)return 1;
  drag=sizing=-1;
  drawing=0;
  popup=menu=regionCount=0;
  mx=clamp(mx,0,W-1);my=clamp(my,0,H-1);
  for(int j=0;j<N;j++){
    Window *t=&win[j];
    if(!t->active){*t=initialWindow(j);continue;}
    t->lift=0;
    t->w=min(t->w,W);
    t->h=min(t->h,workHeight);
    t->x=clamp(t->x+(W-ow)/2,0,W-t->w);
    t->y=clamp(t->y+(H-oh)/2,40,dockY-t->h);
  }
  if(remember)landscape(); // init() will render the first wallpaper itself.
  return 1;
}
static void restoreScreen(void){
  resolutions[0].w=vgaBootW; resolutions[0].h=vgaBootH;
  if(mounted && vgaActive && !requestedWidth && fs.pad[3]==0x76 && fs.pad[2])
    setScreen(fs.pad[2],0);
}
static void screenPage(int x,int y,int click){
  if(!click){
    card(x,y+47,414,62,light);
    txt(x+12,y+54,white,vgaActive?"Apertum VGA   /   QEMU Standard VGA":"UEFI GOP   /   Резервный режим");
    int u=txt(txt(x+12,y+80,muted,num(W)),y+80,muted," x ");
    u=txt(u,y+80,muted,num(H));
    u=txt(u,y+80,muted,"    32 бита");
    if(vgaActive)txt(txt(u+18,y+80,muted,num(vgaMemoryKiB/1024)),y+80,muted," МиБ");
    txt(x,y+125,white,"Разрешение экрана");
    if(!vgaActive){
      txt(x,y+161,muted,"Режим задаётся в меню загрузки.");
      txt(x,y+189,muted,safeBoot?"Выбран безопасный запуск.":"Для смены нужен QEMU Standard VGA.");
      return;
    }
  }
  if(!vgaActive)return;
  for(int i=0;i<SCREEN_OPTIONS;i++){
    int u=x+(i%2)*210,v=y+154+(i/2)*45;
    ScreenMode m=resolutions[i];
    int ok=screenReady(i);
    if(click){
      if(ok && hit(u,v,202,34)){
        if(!setScreen(i,1))notify("Не удалось сменить режим экрана");
        return;
      }
    }else if(ok){
      button(u,v,202,m.label,i && W==m.w && H==m.h);
    }else txt(u+12,v+8,muted,"Недоступно");
  }
  if(!click)txt(x,y+299,muted,liveMode?"В Live выбор действует до выключения."
     :ioError?"Сбой записи на диск.":"Выбор сохранится для обычной загрузки.");
}
static void screenCommand(char *input){
  if(input[5]){
    int i;
    char *m=input+6;
    if(eq(m,"auto"))i=0;
    else for(i=1;i<SCREEN_OPTIONS;i++){
      char s[32];copy(s,num(resolutions[i].w));copy(s+length(s),"x");
      copy(s+length(s),num(resolutions[i].h));
      if(eq(m,s))break;
    }
    if(!setScreen(i,1)){
      logline("Mode unavailable. Use F5 > 5 for supported modes.");
      return;
    }
  }
  logline(vgaActive?"Apertum VGA / QEMU StdVGA 1234:1111":"UEFI GOP / firmware framebuffer");
  char m[80];copy(m,num(W));copy(m+length(m)," x ");copy(m+length(m),num(H));
  copy(m+length(m),swapRGB?"  RGB 32 bpp":"  BGR 32 bpp");logline(m);
  copy(m,"Stride: ");copy(m+length(m),num(pitch));copy(m+length(m)," px");
  if(vgaActive){
    copy(m+length(m),"   VRAM: ");copy(m+length(m),num(vgaMemoryKiB));
    copy(m+length(m)," KiB");
  }
  logline(m);
  if(vgaActive)logline("F5 > 5  |  video 1280x720  |  video auto");
}
