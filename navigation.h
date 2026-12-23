// Title shortcuts and the dock share the same drawing and click geometry.
static int titleStrip(int x,int y,int w,int click) {
  static const int pinned[]={HOME,FILES,NOTE,TERM,SET};
  int start=x+w-126-276;
  for (int i=0;i<5;i++) {
    int u=start+i*40, a=pinned[i];
    int over=hit(u,y+4,39,38);
    if (click) {
      if (over) { openapp(a); return 1; }
    } else {
      if (over) card(u,y+4,39,38,mint);
      icon(a,u+2,y+6);
    }
  }
  if (!click) button(start+204,y+6,64,"Все",0);
  else if (hit(start+204,y+6,64,34)) { toggleMenu(); return 1; }
  return 0;
}

enum { DOCK_ACTIONS=4, DOCK_SHOW, DOCK_NEW, DOCK_FILE, DOCK_CLOSE, DOCK_OTHER };
static int dockTarget;
static void dockContext(int a) {
  menu=0;
  popup=DOCK_ACTIONS;
  dockTarget=a;
  px=clamp(226+a*DOCK_CELL-90,8,W-266);
  drag=sizing=-1;
}
static void dockMenu(int click) {
  int a=dockTarget, other=-1, copies=0;
  // Oldest to newest makes repeated "Next window" cycle through all copies.
  for (int j=0;j<windowCount;j++) {
    int id=order[j];
    if (id<APP_END || !win[id].active || appFor(id)!=a) continue;
    if (other<0) other=id;
    copies++;
  }
  int ids[5], count=0;
  char *labels[5];
  if (win[a].active) {
    ids[count]=DOCK_SHOW;
    labels[count++]="Показать окно";
  }
  if (other>=0) {
    ids[count]=DOCK_OTHER;
    labels[count++]="Следующее окно";
  }
  ids[count]=DOCK_NEW;
  labels[count++]=a==NOTE ? "Новый файл" : a==PAINT ? "Новый рисунок" : "Новое окно";
  if (a==FILES) { ids[count]=DOCK_FILE; labels[count++]="Новый файл"; }
  if (win[a].active) { ids[count]=DOCK_CLOSE; labels[count++]="Закрыть окно"; }
  int h=54+count*40;
  py=dockY-h-6;
  if (!click) {
    surface(px,py,256,h,ink,1);
    txt(px+16,py+14,mint,clipName(title[a],copies?15:24));
    if (copies) txt(px+167,py+14,mint,num(copies+1));
  } else popup=0;
  for (int i=0;i<count;i++) {
    int y=py+42+40*i;
    if (!click) button(px+12,y,232,labels[i],0);
    else if (hit(px+12,y,232,34)) {
      if (ids[i]==DOCK_SHOW) openapp(a);
      if (ids[i]==DOCK_OTHER) openapp(other);
      if (ids[i]==DOCK_NEW) newWindow(a);
      if (ids[i]==DOCK_FILE) newfile();
      if (ids[i]==DOCK_CLOSE) closeApp(a);
      return;
    }
  }
}
