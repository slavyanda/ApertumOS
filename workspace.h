// One card per independent frame, including minimized frames. Tabs are
// selected within their frame and remain individually accessible in F8.
enum { RUN_PANEL=16, VIEW_PANEL, ALT_PANEL, QUICK_PANEL };
static int viewIndex;
static int viewFrame(int rank) {
  int n=0;
  for (int j=windowCount-1;j>=0;j--) {
    int id=order[j];
    Window *t=&win[id];
    if (!t->active || t->owner!=desk || (t->frame && !t->current)) continue;
    if (rank==n++) return id;
  }
  return rank<0 ? n : -1;
}

static void showDesktop(void) {
  popup=menu=0;
  int any=0;
  for (int i=0;i<windowCount;i++) {
    if (win[i].owner!=desk) continue;
    if (!desktopMode) {
      win[i].saved=win[i].shown;
      any|=win[i].shown;
      win[i].shown=0;
    } else {
      win[i].shown=win[i].active && win[i].saved;
      win[i].saved=0;
    }
  }
  desktopMode=any;
}
static void openView(int mode) {
  menu=0;
  viewIndex=0;
  if (mode==2) calendarMonth=-1;
  popup=popup==mode ? 0 : mode;
}
static void chooseFrame(void) {
  int id=viewFrame(viewIndex);
  popup=0;
  if (id>=0) openapp(id);
}
static void moveView(int stepBy) {
  int n=viewFrame(-1);
  viewIndex=n ? ((viewIndex+stepBy)%n+n)%n : 0;
}
static void workspaceView(int click) {
  int x=(W-824)/2, y=(H-414)/2;
  int n=viewFrame(-1);
  viewIndex=clamp(viewIndex,0,max(n-1,0));
  if (!click) {
    glass(0,0,W,dockY,0,0x0b2548,80);
    surface(x,y,824,394,ink,1);
    uiText(x+28,y+22,white,popup==ALT_PANEL?"Переключение окон":"Представление задач");
    uiText(x+530,y+22,muted,"Стрелки   Enter   Esc");
    if (!n) uiText(x+313,y+157,muted,"Открытых окон нет");
    if (n>8) {
      button(x+688,y+14,48," < ",0);
      button(x+744,y+14,48," > ",0);
    }
  } else if (n>8) {
    if (hit(x+688,y+14,48,34)) { viewIndex=max(0,viewIndex-8); return; }
    if (hit(x+744,y+14,48,34)) { viewIndex=min(n-1,viewIndex+8); return; }
  }
  for (int j=0;j<8;j++) {
    int row=viewIndex/8*8+j;
    if (row>=n) break;
    int id=viewFrame(row), a=appFor(id), u=x+24+196*(j%4), v=y+62+112*(j/4);
    int hover=hit(u,v,184,100);
    if (click) {
      if (hover) { viewIndex=row; chooseFrame(); return; }
      continue;
    }
    card(u,v,184,100,row==viewIndex ? mint : hover ? muted : light);
    card(u+2,v+2,180,96,panel);
    icon(a,u+14,v+16);
    uiText(u+58,v+23,white,uiLabel(title[a],112));
    int end=uiText(u+14,v+66,muted,win[id].shown ? "На экране" : "Свёрнуто");
    if (win[id].number) uiText(uiText(end,v+66,muted,"   #"),v+66,mint,num(win[id].number));
  }
  for (int i=0;i<3;i++) {
    int u=x+24+260*i;
    if (click) {
      if (hit(u,y+312,252,54)) { changeDesk(i); popup=0; return; }
    } else {
      char label[]="Рабочий стол 1";
      label[sizeof label-2]+=i;
      card(u,y+312,252,54,desk==i ? mint : hit(u,y+312,252,54) ? panel : light);
      uiText(u+70,y+330,desk==i ? ink : white,label);
    }
  }
  if (click && !hit(x,y,824,394)) popup=0;
}

// Run resolves known shell names and exact paths. It never routes arbitrary
// text to the terminal or executes an imported package automatically.
static char runText[160];
static int runPos,runError;
static void runOpen(void) {
  menu=runPos=runError=0;
  runText[0]=0;
  popup=RUN_PANEL;
}
static void runItem(void) {
  static const struct { char *name; int app; } aliases[]={
    {"explorer",FILES},{"files",FILES},{"notepad",NOTE},{"cmd",TERM},
    {"terminal",TERM},{"wt",TERM},{"calc",CALC},{"control",SET},
    {"settings",SET},{"taskmgr",START_TASKS},{"mspaint",PAINT},
    {"paint",PAINT},{"recycle",START_TRASH},
#ifdef APERTUM_VM
    {"browser",BROWSER},
#endif
  };
  char name[sizeof runText];
  copy(name,runText);
  int n=length(name);
  if (!n) { runError=1; return; }
  for (int i=0;i<n;i++)
    if (name[i]>='A' && name[i]<='Z') name[i]+='a'-'A';
  if (n>4 && eq(name+n-4,".exe")) name[n-4]=0;
#ifdef APERTUM_VM
  if (eq(name,"journal") || eq(name,"monitor") || eq(name,"top")) {
    if (!nativeLaunch(eq(name,"journal") ? NATIVE_JOURNAL : NATIVE_MONITOR,-1)) runError=1;
    return;
  }
  if (eq(name,"edit") || starts((B *)name,"edit ")) {
    if (!nativeLaunch(NATIVE_EDITOR,name[4]?resolve(runText+5):file)) runError=1;
    return;
  }
  if (eq(name,"talk")) {
    if (!nativeLaunch(NATIVE_TALK,-1)) runError=1;
    return;
  }
  if (eq(name,"plot")) {
    if (!nativeLaunch(NATIVE_GRAPH,-1)) runError=1;
    return;
  }
  if (eq(name,"find") || starts((B *)name,"find ")) {
    if (!findDocuments(name[4]?runText+5:runText+4)) runError=1;
    return;
  }
  if (eq(name,"switch") || eq(name,"switchuser")) {
    if (!sessionSuspend()) runError=1;
    return;
  }
  if (eq(name,"users") || eq(name,"netplwiz")) { accountsOpen(); return; }
  if (eq(name,"services.msc") || eq(name,"svc")) { serviceCommand("svc"); return; }
#endif
  for (U i=0;i<sizeof aliases/sizeof aliases[0];i++)
    if (eq(name,aliases[i].name)) {
      popup=0; launchId(aliases[i].app); return;
    }
  int id=resolve(runText);
  if (id==ROOT) {
    popup=0; openLocal(FILES); form=0; pkgView=-1; enterDir(ROOT); return;
  }
  if (id>=0 && id<COUNT && !hidden(id) && (nodes[id].type==TXT || nodes[id].type==DIR)) {
    popup=0; launchId(BUILTIN+id); return;
  }
  runError=1;
}
static void runPanel(int click) {
  int x=22,y=dockY-258;
  if (click) {
    if (hit(x+228,y+186,120,34)) runItem();
    else if (!hit(x,y,504,236) || hit(x+360,y+186,122,34)) popup=0;
    else if (hit(x+26,y+104,450,42)) {
      int col=(mx-x-34)/9;
      runPos=tailStart(runText,runPos,46);
      while (col-->0 && runText[runPos]) runPos=step(runText,runPos);
    }
    return;
  }
  surface(x,y,504,236,panel,1);
  icon(TERM,x+22,y+17);
  uiText(x+69,y+26,white,"Выполнить");
  uiText(x+24,y+68,muted,"Введите имя программы или путь к файлу или папке.");
  card(x+22,y+102,460,42,ink);
  box(x+30,y+142,444,2,mint);
  int first=tailStart(runText,runPos,46), col=0;
  for (int p=first;p<runPos;p=step(runText,p)) col++;
  txt(x+34,y+112,white,clipName(runText+first,48));
  box(x+34+9*col,y+112,2,18,mint);
  uiText(x+24,y+154,runError?0xe45151:muted,runError?"Не удалось найти программу или документ":"explorer, notepad, calc, cmd, taskmgr");
  button(x+228,y+186,120,"ОК",1);
  button(x+360,y+186,122,"Отмена",0);
}

#include "desktop_selection.h"
static int shortcutFocus,lastShortcut=-1;
static L shortcutTime;
static ShortcutSet shortcuts={0,-1,-1};
static ShortcutDrag marquee;

static void resetShortcuts(void) {
  lastShortcut=-1;
  shortcutFocus=marquee.pressed=0;
  shortcuts=(ShortcutSet){0,-1,-1};
}
static int desktopFree(int x,int y) {
  if (y>=dockY) return 0;
  for (int j=windowCount-1;j>=0;j--) {
    Window *t=win+order[j];
    if (t->shown && (t->full || (x>=t->x && x<t->x+t->w && y>=t->y && y<t->y+t->h)))
      return 0;
  }
  return 1;
}
static int desktopPointer(int click,int right,int down) {
  int blocked=lock || dialog || menu || popup;
  if (!marquee.pressed) {
    if (right || (click && (blocked || !desktopFree(mx,my)))) resetShortcuts();
    return 0;
  }
  if (blocked) resetShortcuts();
  else if (right) {
    shortcuts=marquee.before;
    marquee.pressed=0;
  } else {
    unsigned visible=0;
    for (int i=0;i<SHORTCUT_COUNT;i++)
      if (desktopFree(64,shortcutTile(i).y+28)) visible|=1u<<i;
    shortcutMove(&marquee,&shortcuts,mx,min(my,dockY-1),visible);
    marquee.pressed=down;
    if (!down) shortcutFocus=1;
  }
  return 1;
}

static void launchShortcut(int i) {
  resetShortcuts();
  menu=popup=0;
  if (i==0 || i==2) {
    openLocal(FILES);
    form=0; pkgView=-1;
    enterDir(i==0?ROOT:INBOX);
  } else if (i==1) launchId(START_TRASH);
  else if (i==3) openLocal(NOTE);
  else if (i==4) openLocal(SET);
#ifdef APERTUM_INSTALLER
  else if (i==5) ssdOpen();
#endif
}
static void desktopShortcuts(int click) {
  static const int ids[]={ICON_COMPUTER,ICON_TRASH,FILES,NOTE,SET,
#ifdef APERTUM_INSTALLER
    ICON_INSTALL,
#endif
  };
  _Static_assert(sizeof ids/sizeof ids[0]==SHORTCUT_COUNT,"desktop shortcut count");
  static char *labels[]={"Этот компьютер","Корзина","Загрузки","Блокнот","Параметры","Установить"};
  for (int i=0;i<SHORTCUT_COUNT;i++) {
    ShortcutRect t=shortcutTile(i);
    int y=t.y, over=hit(t.x,y,t.w,t.h);
    if (click) {
      if (!over) continue;
      shortcutFocus=1;
      int modified=keyboard.ctrl || keyboard.shift;
      if (!modified && lastShortcut==i && deleteClock()-shortcutTime<=50)
        launchShortcut(i);
      else {
        shortcutTime=deleteClock();
        lastShortcut=modified ? -1 : i;
        shortcutChoose(&shortcuts,i,keyboard.ctrl,keyboard.shift);
      }
      return;
    }
    int chosen=!!(shortcuts.bits&(1u<<i));
    if (chosen || (over && !marquee.pressed && !menu && !popup && !dialog)) {
      glass(t.x,y,t.w,t.h,8,0xffffff,chosen?170:55);
      glass(t.x+1,y+1,t.w-2,t.h-2,7,0x154287,chosen?124:55);
      if (chosen) glass(t.x+42,y+t.h-4,32,2,1,0xc0eaff,256);
    }
    icon(ids[i],47,y+12);
    int x=64-uiWidth(labels[i])/2;
    uiText(x+1,y+55,0x0c244e,labels[i]);
    uiText(x,y+54,0xffffff,labels[i]);
  }
  if (click) {
    lastShortcut=-1;
    shortcutBegin(&marquee,&shortcuts,mx,my,keyboard.ctrl,keyboard.shift);
  } else if (marquee.pressed && marquee.moved) {
    // Composited with the wallpaper, so windows and the taskbar stay above it.
    ShortcutRect r=marquee.area;
    if (!solid) glass(r.x,r.y,r.w,r.h,0,0x2b91ef,68);
    U edge=0x9edbff;
    box(r.x,r.y,r.w,1,edge);
    box(r.x,r.y+r.h-1,r.w,1,edge);
    box(r.x,r.y,1,r.h,edge);
    box(r.x+r.w-1,r.y,1,r.h,edge);
  }
}

static int shortcutKey(int k) {
  if (keyboard.super || keyboard.alt || menu || popup || (k>=59 && k<=68) ||
      k==71 || k==87 || k==93 || k==15 || (keyboard.ctrl && keyboard.shift && k==1)) {
    resetShortcuts();
    return 0;
  }
  if (!shortcutFocus && !marquee.pressed && front()>=0) return 0;
  lastShortcut=-1;
  if (marquee.pressed) {
    if (k==1) {
      shortcuts=marquee.before;
      marquee.pressed=0;
    }
    return 1;
  }
  if (keyboard.ctrl && k==30) {
    shortcuts=(ShortcutSet){SHORTCUT_ALL,0,0};
    shortcutFocus=1;
    return 1;
  }
  if (k==72 || k==80 || k==75 || k==77) {
    int next=shortcuts.cursor,stepBy=k==72 || k==75 ? -1 : 1;
    if (next<0) next=stepBy<0 ? SHORTCUT_COUNT-1 : 0;
    else next=clamp(next+stepBy,0,SHORTCUT_COUNT-1);
    shortcutChoose(&shortcuts,next,0,keyboard.shift);
    shortcutFocus=1;
    return 1;
  }
  if (!shortcutFocus) return 0;
  if (k==1) resetShortcuts();
  if (k==28 && shortcuts.bits && !(shortcuts.bits&(shortcuts.bits-1)))
    launchShortcut(shortcutFirst(shortcuts.bits));
  // Do not leak Delete, Ctrl+X or text into a window behind the selection.
  return 1;
}

static int workspaceKey(int k,char c) {
  if (lock || dialog) return 0;
  int super=keyboard.super, alt=keyboard.alt, ctrl=keyboard.ctrl, shift=keyboard.shift;
  if (shortcutKey(k)) return 1;
  if (k==1 && popup) { popup=0; return 1; }
#ifdef APERTUM_VM
  if (popup==ACCOUNT_PANEL) { accountsKey(k,keyCharacter(k,0)); return 1; }
  if (popup==SERVICE_PANEL) return 1;
  if (super && k==33) { if (!findDocuments("")) notify("Не удалось открыть поиск"); return 1; }
  if (super && k==38) { lock=passlen ? 3 : 1; return 1; }
#endif
  if (super) {
    if (k==15) { openView(VIEW_PANEL); return 1; }
    if (k==19) { runOpen(); return 1; }
    if (k==18) { newWindow(FILES); return 1; }
    if (k==23) { openLocal(SET); return 1; }
    if (k==31) { if (!menu) toggleMenu(); return 1; }
    if (k==32) { showDesktop(); return 1; }
    if (k==30) { openView(QUICK_PANEL); return 1; }
    if (k==49) { openView(2); unread=0; return 1; }
    if (k==57) { ru^=1; return 1; }
    if (k>=2 && k<=10) {
      Taskbar bar=taskbarLayout();
      if (k-2<bar.count) openLocal(bar.ids[k-2]);
      return 1;
    }
  }
  if (alt && k==15) {
    if (popup!=ALT_PANEL) {
      openView(ALT_PANEL);
      int focus=front();
      if (focus<0) return 1;
      int rank=0;
      for (int j=windowCount-1;j>=0;j--) {
        int id=order[j];
        if (id==focus) { viewIndex=rank; break; }
        Window *t=&win[id];
        if (t->active && t->owner==desk && (!t->frame || t->current)) rank++;
      }
    }
    moveView(shift?-1:1);
    return 1;
  }
  if (popup==ALT_PANEL || popup==VIEW_PANEL) {
    if (k==28) chooseFrame();
    else if (k==75 || k==77 || k==15 || k==72 || k==80)
      moveView(k==75 || (k==15 && shift)?-1:k==72?-4:k==80?4:1);
    return 1;
  }
  if (popup==RUN_PANEL) {
    if (k==28) runItem();
    else if (k==83 && ctrl) {
      int mode=DELETE_WORD;
      deleteText(runText,&runPos,&mode);
    } else if (!alt && !super) {
      runError=0;
      edit(runText,&runPos,sizeof runText,k,c,ru);
    }
    return 1;
  }
  return 0;
}
static void quickPanel(int click) {
  int x=W-382, y=dockY-257;
  if (!click) {
    surface(x,y,366,244,ink,1);
    uiText(x+22,y+20,white,"Быстрые настройки");
    uiText(x+22,y+202,muted,ioError?"Ошибка записи":liveMode?"Сеанс Live":"ApertumOS");
    button(x+188,y+192,156,"Все параметры",0);
  }
  char *labels[]={nic?"Сеть":"Без сети","Звук","Тема","Эффекты","Анимация","Задачи"};
  int state[]={!!nic,!!audioAvailable(),!!palette,!solid,!still,0};
  for (int i=0;i<6;i++) {
    int u=x+20+111*(i%3), v=y+58+61*(i/3);
    if (!click) {
      card(u,v,102,51,state[i]?mint:hit(u,v,102,51)?panel:light);
      uiText(u+(102-uiWidth(labels[i]))/2,v+16,state[i]?ink:white,labels[i]);
    } else if (hit(u,v,102,51)) {
      if (i==0) popup=3;
      if (i==1) { openLocal(SET); settingsPage=2; }
      if (i==2) { autoTheme=0; setPalette((palette+1)%3); manualPalette=palette; }
      if (i==3) solid^=1;
      if (i==4) still^=1;
      if (i==5) modal(TASKS);
      return;
    }
  }
  if (click) {
    if (hit(x+188,y+192,156,34)) openLocal(SET);
    else if (!hit(x,y,366,244)) popup=0;
  }
}
static void drawTaskbar(char *time) {
  Taskbar bar=taskbarLayout();
  int y=dockY, x=bar.left;
  glass(0,y,W,56,0,ink,solid?256:232);
  box(0,y,W,1,light);
  if (hit(x,y,48,56) || menu) card(x+2,y+5,44,46,panel);
  icon(ICON_START,x+7,y+11);
  x+=48;
  glass(x+2,y+10,bar.search-4,36,18,light,256);
  glass(x+3,y+11,bar.search-6,34,17,panel,256);
  glass(x+14,y+19,14,14,7,muted,256);
  glass(x+16,y+21,10,10,5,panel,256);
  for (int i=0;i<6;i++) box(x+25+i,y+30+i,2,2,muted);
  if (bar.search>100) uiText(x+39,y+19,muted,"Поиск");
  x+=bar.search;
  if (hit(x,y,48,56) || popup==VIEW_PANEL) card(x+3,y+5,42,46,panel);
  glass(x+10,y+16,20,18,4,muted,256);
  glass(x+18,y+21,20,18,4,light,256);
  glass(x+20,y+23,16,14,3,white,256);
  if (desk) uiText(x+22,y+20,ink,num(desk+1));
  for (int j=0;j<bar.count;j++) {
    int a=bar.ids[j], u=bar.apps+bar.cell*j, cx=u+bar.cell/2;
    int over=hit(u,y,bar.cell,56), focus=front();
    int current=focus>=0 && appFor(focus)==a;
    if (current || over) card(u+2,y+4,bar.cell-4,48,panel);
    if (bar.cell>=36) icon(a,cx-17,y+10-hoverLift[a]);
    else compactIcon(a,cx-13,y+14-hoverLift[a]);
    if (win[a].active) {
      int len=current?18:7;
      glass(cx-len/2,y+47,len,3,1,current?mint:muted,256);
      if (extraFor(a)>=0) box(cx+len/2+3,y+47,3,3,mint);
    }
    if (over && !marquee.pressed && !popup && !menu && !dialog && drag<0) {
      char *s=uiLabel(title[a],176);
      int width=uiWidth(s)+24;
      card(cx-width/2,y-45,width,34,ink);
      uiText(cx-width/2+12,y-37,white,s);
    }
  }
  if (bar.left>160) {
    int l=22;
    if (ioError) uiText(l,y+19,0xd64442,"Ошибка диска");
    else if (liveMode) uiText(l,y+19,muted,"ApertumOS   Live");
    else uiText(l,y+19,muted,"ApertumOS");
  }
  if (hit(W-260,y,54,56)) card(W-260,y+6,54,44,panel);
  uiText(W-250,y+19,white,ru?"РУС":"ENG");
  if (hit(W-206,y,86,56) || popup==QUICK_PANEL) card(W-206,y+6,86,44,panel);
  int u=W-193;
  glass(u,y+18,20,15,2,white,256);
  box(u+2,y+20,16,11,ink);
  box(u+9,y+33,2,3,white); box(u+5,y+36,10,2,white);
  if (!nic) for (int i=0;i<10;i++) box(u+6+i,y+21+i,2,1,muted);
  box(u+36,y+25,6,8,white);
  for (int i=0;i<6;i++) box(u+42+i,y+25-i,1,8+2*i,white);
  if (audioAvailable()) {
    for (int i=-5;i<=5;i++) box(u+55-i*i/9,y+28+i,2,1,white);
  } else for (int i=0;i<7;i++) {
    box(u+51+i,y+25+i,2,2,muted);
    box(u+57-i,y+25+i,2,2,muted);
  }
  if (hit(W-119,y,104,56) || popup==2) card(W-119,y+5,104,46,panel);
  char stamp[]="00.00.2000", clock[]="00:00";
  time2(stamp,rtc(7)); time2(stamp+3,rtc(8)); time2(stamp+8,rtc(9));
  memcpy(clock,time,5);
  uiText(W-28-uiWidth(clock),y+9,white,clock);
  uiText(W-28-uiWidth(stamp),y+28,white,stamp);
  if (unread) glass(W-25,y+13,7,7,3,mint,256);
  box(W-13,y+11,1,34,muted);
}
static void taskbarClick(void) {
  Taskbar bar=taskbarLayout();
  int a=barApp(&bar,mx);
  if (mx>=W-15) showDesktop();
  else if (mx>=W-119) { openView(2); unread=0; }
  else if (mx>=W-206) openView(QUICK_PANEL);
  else if (mx>=W-260) { ru^=1; popup=menu=0; }
  else if (a>=0) {
    menu=popup=desktopMode=0;
    int top=front();
    if (top>=0 && appFor(top)==a) win[top].shown=0;
    else openLocal(a);
  } else if (mx>=bar.apps-48 && mx<bar.apps) openView(VIEW_PANEL);
  else if (mx>=bar.left && mx<bar.apps-48) toggleMenu();
  else popup=menu=0;
}

static int edgePreview;
static L titlePress;
static L titleTab;
static int titleX,titleY,originX,originY;
static void dragTitle(int a,int x,int y) {
  Window *t=&win[a];
  L now=deleteClock();
  if (titlePress && titleTab==t->tab && now-titlePress<=50 && mx-titleX<=4 && titleX-mx<=4 &&
      my-titleY<=4 && titleY-my<=4) {
    t->full^=1;
    titlePress=0;
    return;
  }
  titleTab=t->tab; titlePress=now; titleX=mx; titleY=my;
  drag=a;
  originX=t->snapped ? t->restoreX : t->x;
  originY=t->snapped ? t->restoreY : t->y;
  dx=mx-x; dy=my-y;
}
static void moveTitle(void) {
  Window *t=win+drag;
  if (t->full || t->snapped) {
    if (mx==titleX && my==titleY) return;
    int width=t->full?W:t->w;
    floatWindow(t);
    dx=dx*t->w/width;
  }
  t->x=clamp(mx-dx,0,W-t->w);
  t->y=clamp(my-dy,0,dockY-t->h);
  edgePreview=snapEdge(mx,my);
}
static void drawSnap(void) {
  if (drag<0 || !edgePreview) return;
  Window dest=win[drag];
  placeWindow(&dest,edgePreview);
  int x=dest.full ? 0 : dest.x, w=dest.full ? W : dest.w;
  glass(x+6,6,w-12,dockY-12,16,mint,88);
  glass(x+8,8,w-16,dockY-16,15,ink,90);
}
