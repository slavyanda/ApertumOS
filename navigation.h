// The drawn tabs and their click targets use the same ordered membership.
// Keep a free drag area before the minimize/maximize/close controls.
static int titleStrip(int id,int x,int y,int w,int click) {
  int ids[BUILTIN], count=tabsIn(id,ids);
  if (!count) return 0;
  int cell=min(174,(w-188)/count);
  for (int i=0;i<count;i++) {
    int u=x+cell*i, target=ids[i], a=appFor(target);
    int current=target==id, over=hit(u+3,y+3,cell-4,40);
    int close=count>1 && cell>=144;
    int remove=close && hit(u+cell-25,y+10,22,25);
    if (click) {
      if (!over) continue;
      if (remove) requestClose(target);
      else if (!current) openapp(target);
      else return 0; // the selected tab can be used to drag its frame
      return 1;
    }
    if (current || over)
      glass(u+3,y+3,cell-5,40,9,mint,current ? 48 : 25);
    if (current) box(u+12,y+43,cell-18,2,id==front()?mint:muted);
    icon(a,u+(cell<48 ? 4 : 8),y+6);
    int columns=(cell-(close ? 72 : 52))/9;
    if (columns>=4) {
      int numbered=a<BUILTIN && (target>=APP_END || extraFor(a)>=0);
      int suffix=numbered ? 2+length(num(win[target].number)) : 0;
      int end=u+47;
      if (columns-suffix>=4)
        end=uiText(end,y+14,current ? white : muted,clipName(title[a],columns-suffix));
      if (numbered && suffix<=columns)
        txt(txt(end,y+14,muted," #"),y+14,white,num(win[target].number));
    }
    if (close) {
      if (remove) card(u+cell-25,y+10,22,25,0xc44050);
      for (int z=0;z<9;z++) {
        box(u+cell-19+z,y+18+z,2,2,remove ? 0xffffff : muted);
        box(u+cell-11-z,y+18+z,2,2,remove ? 0xffffff : muted);
      }
    }
  }
  return 0;
}

enum { DOCK_ACTIONS=4, DOCK_SHOW, DOCK_NEW, DOCK_FILE, DOCK_CLOSE, DOCK_OTHER };
static int dockTarget;
static void dockContext(int a) {
  menu=0;
  popup=DOCK_ACTIONS;
  dockTarget=promote(preferredWindow(a));
  Taskbar bar=taskbarLayout();
  px=clamp(barIconX(&bar,a)+bar.cell/2-128,8,W-266);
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
  labels[count++]=a==PAINT ? "Новый рисунок" : "Новое окно";
  if (a==FILES || a==NOTE) { ids[count]=DOCK_FILE; labels[count++]="Новый файл"; }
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
      if (ids[i]==DOCK_CLOSE) requestClose(a);
      return;
    }
  }
}
