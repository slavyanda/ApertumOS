static int unread, hoverLift[N];
// The same geometry drives pointer input and the two panels.
static int dockCount(void){
  int n=BUILTIN;
  for(int i=BUILTIN;i<N;i++) if(win[i].active)n=i+1;
  return n;
}
static int dockLeft(void){return (W-48*dockCount()-80)/2;}
static int dockSlot(int i){return dockLeft()+66+48*i;}
static int dockHit(int i){return hit(dockSlot(i),H-65,48,54);}
static void markA(int x,int y,U c) {
  for(int i=0;i<19;i++){
    box(x+10-i*5/9,y+i,4,1,c);
    box(x+10+i*5/9,y+i,4,1,c);
  }
  box(x+7,y+13,11,3,c);
}
static void drawPanel(char *clock){
  U fg=0xf5f9ff,dim=0xc4d1e8,bar=0x101c35,over=0x2d4161,teal=0x74ecd1;
  glass(0,0,W,40,0,bar,solid?256:225);
  if(menu||hit(6,3,226,34))card(6,3,226,34,over);
  markA(16,10,teal);
  txt(50,11,fg,"Apertum");
  txt(134,11,dim,"Приложения");
  if(hit(242,3,84,34))card(242,3,84,34,over);
  txt(255,11,dim,"Задачи");
  for(int i=0;i<3;i++) {
    int u=W/2-58+40*i;
    card(u,6,36,28,desk==i?teal:hit(u,6,36,28)?over:bar);
    txt(u+14,11,desk==i?bar:fg,num(i+1));
  }
  if(hit(W-302,3,78,34))card(W-302,3,78,34,over);
  txt(W-294,11,ioError?0xff927d:teal,ioError?"Сбой":liveMode?"Live":bootTransport==DISK_SATA?"SATA0":"IDE");
  if(hit(W-228,3,92,34))card(W-228,3,92,34,over);
  glass(W-219,17,7,7,3,nic?teal:dim,256);
  txt(W-204,11,dim,nic?"Сеть":"Офлайн");
  if(hit(W-137,3,86,34))card(W-137,3,86,34,over);
  glass(W-132,17,7,7,3,unread?0xf9bd79:dim,256);
  char minute[6]={0};memcpy(minute,clock,5);txt(W-114,11,fg,minute);
  if(hit(W-48,3,40,34))card(W-48,3,40,34,over);
  glass(W-37,12,18,18,9,fg,256);
  glass(W-35,14,14,14,7,bar,256);
  box(W-32,10,8,7,bar);box(W-29,9,2,11,fg);
  int x=dockLeft(),w=W-2*x;
  glass(x,H-66,w,58,21,0xc1cfef,100);
  glass(x+1,H-65,w-2,56,20,bar,solid?256:227);
  if(hit(x+6,H-65,50,54))card(x+9,H-59,42,42,over);
  for(int i=0;i<9;i++)glass(x+18+10*(i%3),H-51+10*(i/3),6,6,2,fg,256);
  box(x+58,H-52,1,29,over);
  for (int i=0;i<N;i++) {
    if(i>=BUILTIN && !win[i].active)continue;
    int u=dockSlot(i);
    if(front()==i || dockHit(i))card(u+2,H-61,44,43,over);
    icon(i,u+7,H-56-hoverLift[i]);
    if(win[i].active)
      glass(u+16,H-16,16,3,1,win[i].shown?teal:dim,256);
    if(!menu && !dialog && !popup && dockHit(i)){
      card(u-45,H-105,138,29,bar);
      txt(u-35,H-100,fg,win[i].shown&&front()==i?"Свернуть":clipName(title[i],13));
    }
  }
  if(!menu && !dialog && !popup && hit(x+6,H-65,50,54)){
    card(x-20,H-105,132,29,bar);txt(x-8,H-100,fg,"Поиск   F12");
  }
}
static int panelClick(void) {
  if(hit(6,3,226,34)||hit(dockLeft()+6,H-65,50,54)){toggleMenu();return 1;}
  if(hit(242,3,84,34)){popup=0;modal(TASKS);return 1;}
  for(int i=0;i<3;i++)if(hit(W/2-58+40*i,6,36,28)){
    changeDesk(i);popup=menu=0;return 1;
  }
  if(hit(W-302,3,74,34)){settingsPage=0;openapp(SET);return 1;}
  if(hit(W-228,3,91,34)){popup=popup==3?0:3;menu=0;return 1;}
  if(hit(W-137,3,86,34)){popup=popup==2?0:2;menu=0;unread=0;return 1;}
  if(hit(W-48,3,40,34)){popup=0;modal(POWER);return 1;}
  for(int i=0;i<N;i++)if((i<BUILTIN||win[i].active)&&dockHit(i)){
    menu=popup=desktopMode=0;
    if(win[i].shown && front()==i)win[i].shown=0;
    else openapp(i);
    return 1;
  }
  return 0;
}
