// The Start panel shares one layout and one list between click, keyboard
// and paint paths. References in that list are rebuilt from the live index.
enum { START_W=680, START_H=588, START_COLS=6, START_PAGE=14 };
static char query[49];
static int queryPos, choice, details, startAll, startKeyboard, startHeader;
static void resetSearch(void) {
  query[0]=0;
  choice=queryPos=startAll=startKeyboard=startHeader=0;
}

// Case-insensitive matching for the same ASCII and Russian character set
// as the text editor. Uppercase Р–Я cross the UTF-8 lead byte boundary.
static int foldByte(const unsigned char *s,int i) {
  int c=s[i];
  if(c>='A' && c<='Z') return c+32;
  if(c==0xd0 && s[i+1]>=0xa0 && s[i+1]<=0xaf) return 0xd1;
  if(c==0xd0 && s[i+1]==0x81) return 0xd1;
  if(i && s[i-1]==0xd0) {
    if(c>=0x90 && c<=0x9f) return c+32;
    if(c>=0xa0 && c<=0xaf) return c-32;
    if(c==0x81) return 0x91;
  }
  return c;
}
static int containsText(char *s,char *part) {
  const unsigned char *a=(const unsigned char *)s,*b=(const unsigned char *)part;
  if(!*b) return 1;
  for(int i=0;a[i];i++){
    int j=0;
    while(a[i+j] && b[j] && foldByte(a,i+j)==foldByte(b,j)) j++;
    if(!b[j]) return 1;
  }
  return 0;
}
static int startBefore(char *s,char *t) {
  const unsigned char *a=(const unsigned char *)s,*b=(const unsigned char *)t;
  for(int i=0;;i++) {
    int delta=foldByte(a,i)-foldByte(b,i);
    if(delta || !a[i]) return delta<0;
  }
}

enum { ACTION=BUILTIN+COUNT, START_TASKS=ACTION, START_POWER, START_TRASH, START_LOCK, START_JOURNAL, START_MONITOR,
       START_FINDER, START_GRAPH, START_PROFILES, START_SERVICES, START_END };
static char *actions[]={"Диспетчер задач","Питание","Корзина","Блокировка"};
typedef struct { int id; char *label; } StartItem;
static StartItem launchList[START_END];
static int startGrid(void) { return !startAll && !*query; }

static int startResults(void) {
  static char *names[] = {"обзор система home overview", "файлы папки проводник files explorer",
    "блокнот текст заметки notes editor notepad", "терминал консоль terminal shell cmd",
    "настройки параметры оформление тема звук громкость мышь пароль экран обои settings appearance sound volume display",
    "секундомер таймер timer", "калькулятор calculator",
    "рисование рисунок пейнт paint", "галерея фото gallery", "игры games",
#ifdef APERTUM_VM
    "браузер интернет browser web",
#endif
  };
  static char *terms[]={"диспетчер задач задачи tasks","питание выключение перезагрузка power",
                        "корзина trash recycle","блокировка заблокировать lock"};
  int n=0;
  for(int i=0;i<BUILTIN;i++)
    if(containsText(title[i],query) || containsText(names[i],query)) launchList[n++]=(StartItem){i,title[i]};

  if(startGrid()) {
#ifndef APERTUM_VM
    launchList[n++]=(StartItem){START_TASKS,"Задачи"};
#endif
    launchList[n++]=(StartItem){START_TRASH,actions[2]};
  } else {
#ifdef APERTUM_NATIVE
    if (containsText("личный журнал journal",query))
      launchList[n++]=(StartItem){START_JOURNAL,"Личный журнал"};
    if (containsText("монитор процессов monitor top",query))
      launchList[n++]=(StartItem){START_MONITOR,"Монитор процессов"};
    if (containsText("поиск документов текст find documents",query))
      launchList[n++]=(StartItem){START_FINDER,"Поиск документов"};
    if (containsText("графики функции plot graph",query))
      launchList[n++]=(StartItem){START_GRAPH,"Графики"};
    if (containsText("учётные записи пользователи профили users accounts",query))
      launchList[n++]=(StartItem){START_PROFILES,"Учётные записи"};
    if (containsText("системные службы services svc",query))
      launchList[n++]=(StartItem){START_SERVICES,"Системные службы"};
#endif
    for(int j=0;j<COUNT;j++) {
      if(nodes[j].parent!=APPS || nodes[j].type!=APP || nodes[j].name[0]=='@' || hidden(j)) continue;
      char *name=okPkg(j) ? ((Package *)files[j])->name : nodes[j].name;
      if(containsText(name,query) || containsText(nodes[j].name,query))
        launchList[n++]=(StartItem){BUILTIN+j,name};
    }
    if(!*query) {
      // Sort the application directory only. Search keeps applications
      // before system commands and file hits regardless of language.
      for(int i=1;i<n;i++) {
        StartItem current=launchList[i];
        int j=i;
        while(j && startBefore(current.label,launchList[j-1].label)) {
          launchList[j]=launchList[j-1];
          j--;
        }
        launchList[j]=current;
      }
    } else {
      for(int i=0;i<4;i++)
        if(containsText(terms[i],query)) launchList[n++]=(StartItem){ACTION+i,actions[i]};
      for(int j=0;j<COUNT;j++)
        if(nodes[j].type && !hidden(j) && nodes[j].type!=APP && containsText(nodes[j].name,query))
          launchList[n++]=(StartItem){BUILTIN+j,nodes[j].name};
    }
  }
  if(choice>=n) choice=0;
  return n;
}

static void launchId(int id) {
  menu=0;
  if(id<BUILTIN) { openLocal(id); return; }
#ifdef APERTUM_NATIVE
  if (id==START_PROFILES) { accountsOpen();return; }
  if (id==START_SERVICES) { serviceCommand("svc");return; }
  if(id>=START_JOURNAL && id<=START_GRAPH) {
    static const int commands[]={NATIVE_JOURNAL,NATIVE_MONITOR,NATIVE_FINDER,NATIVE_GRAPH};
    if (!nativeLaunch(commands[id-START_JOURNAL],-1))
      notify("Нет свободного процесса или отключена защита памяти");
    return;
  }
#endif
  if(id==START_TASKS) { modal(TASKS); return; }
  if(id==START_POWER) { modal(POWER); return; }
  if(id==START_LOCK) { powerChoice(0); return; }
  if(id==START_TRASH) {
    openLocal(FILES);
    form=0;pkgView=-1;enterDir(ROOT);fileKey(0,'b');
    return;
  }
  int j=id-BUILTIN;
  if(j<0 || j>=COUNT || !nodes[j].type || hidden(j)) return;
  if(nodes[j].type==APP && spawn(j)) return;
  // Select the correct Files instance before modifying its folder state.
  openLocal(FILES);
  form=0;pkgView=-1;enterDir(nodes[j].parent);
  for(int i=0;i<items;i++) if(focusList[i]==j) {
    selection=i;page=i/FILE_ROWS;
    if(nodes[j].type==DIR || nodes[j].type==TXT) activateEntry();
    break;
  }
}

static void startSwitch(void) {
  int all=startGrid();
  resetSearch();
  startAll=all;
}
static int startPage(int n,int delta) {
  if(startGrid() || !n) return 0;
  int p=clamp(choice/START_PAGE+delta,0,(n-1)/START_PAGE);
  if(p==choice/START_PAGE) return 0;
  choice=p*START_PAGE;
  startKeyboard=1;
  startHeader=0;
  return 1;
}
static int launcherScroll(int rows) {
  if(!rows || !hit((W-START_W)/2,H-76-START_H,START_W,START_H)) return 0;
  return startPage(startResults(),rows>0 ? 1 : -1);
}
static void launcherKey(int k,char c) {
  int n=startResults();
  if(k==1){menu=0;return;}
  if(k==15){startHeader^=1;startKeyboard=1;return;}
  if(k==28) {
    if(startHeader) startSwitch();
    else if(n) launchId(launchList[choice].id);
    return;
  }
  if(k==73 || k==81){startPage(n,k==73 ? -1 : 1);return;}
  if(k==72 || k==80 || k==75 || k==77){
    int cols=startGrid() ? START_COLS : n>2 ? 2 : 1;
    int d=k==72 ? -cols : k==80 ? cols : k==75 ? -1 : 1;
    if(n) choice=(choice+n*cols+d)%n;
    startKeyboard=1;
    startHeader=0;
    return;
  }
  if(!*query && k>=2 && k<=11){openLocal(k-2);return;}
  if(k==14 || k==83 || k==79 || c) {
    edit(query,&queryPos,sizeof query,k,c,ru);
    choice=startHeader=0;
    startKeyboard=!!*query;
  }
}

static int startIcon(int id) {
  if(id<BUILTIN) return id;
  if(id==START_TRASH) return ICON_TRASH;
  if(id==START_JOURNAL) return NOTE;
  if(id==START_FINDER) return FILES;
  if(id==START_GRAPH) return CALC;
  if(id==START_TASKS || id==START_MONITOR) return ICON_COMPUTER;
  if(id>=ACTION) return SET;
  int type=nodes[id-BUILTIN].type;
  return type==APP || type==PKG ? BUILTIN : type==TXT ? NOTE : FILES;
}
static char *startDetail(int id) {
  if(id<BUILTIN) return "Приложение";
  if(id>=START_JOURNAL && id<=START_GRAPH) return "Приложение x86-64";
  if(id>=ACTION) return "Система";
  Node *t=nodes+id-BUILTIN;
#ifdef APERTUM_NATIVE
  if(t->type==APP && apxRecord((B *)files[id-BUILTIN])) return "Пакет APX1";
#endif
  if(t->type==APP) return "Пакет A1";
  if(t->type==DIR) return "Папка";
  return t->parent==ROOT ? "Главная" : nodes[t->parent].name;
}

static void startChevron(int x,int y,int dir) {
  for(int i=0;i<6;i++) {
    box(x+i*dir,y+i,2,2,white);
    box(x+i*dir,y+10-i,2,2,white);
  }
}
static void startSearch(int x,int y) {
  glass(x,y,620,46,23,muted,55);
  glass(x+1,y+1,618,44,22,panel,256);
  box(x+26,y+44,568,2,mint);
  glass(x+17,y+14,15,15,7,muted,256);
  glass(x+19,y+16,11,11,5,panel,256);
  for(int i=0;i<7;i++) box(x+29+i,y+26+i,2,2,muted);
  if(*query) txt(x+48,y+14,white,query);
  else uiText(x+52,y+14,muted,"Поиск приложений, файлов и параметров");
  int glyphs=0;
  for(int p=0;p<queryPos;p=step(query,p)) glyphs++;
  box(x+48+9*glyphs,y+14,2,18,mint);
  if(*query) {
    U fg=hit(x+506,y+7,34,32) ? mint : muted;
    for(int i=0;i<11;i++) {
      box(x+517+i,y+17+i,2,2,fg);
      box(x+527-i,y+17+i,2,2,fg);
    }
  }
  glass(x+550,y+7,57,32,16,hit(x+550,y+7,57,32)?light:ink,256);
  uiText(x+568,y+14,white,ru ? "RU" : "EN");
}
static int startRow(int x,int y,int id,char *name,char *hint,int active,int click) {
  int over=hit(x,y,302,52);
  if(click) {
    if(over) launchId(id);
    return over;
  }
  if(active || over) glass(x,y,302,52,9,over ? light : panel,256);
  if(active) glass(x,y+12,3,28,1,mint,256);
  icon(startIcon(id),x+12,y+9);
  uiText(x+60,y+6,white,uiLabel(name,230));
  uiText(x+60,y+27,muted,uiLabel(hint,230));
  return 0;
}
static void startPinned(int x,int y,int click) {
  for(int i=0;i<START_COLS*2;i++) {
    int u=x+28+i%START_COLS*104,v=y+134+i/START_COLS*93;
    int over=hit(u,v,104,86);
    StartItem item=launchList[i];
    if(click) {
      if(over) { launchId(item.id); return; }
    } else {
      int active=startKeyboard && !startHeader && choice==i;
      if(over || active) glass(u,v,104,86,10,over ? light : panel,256);
      if(active) glass(u+36,v+81,32,3,1,mint,256);
      icon(startIcon(item.id),u+35,v+11);
      char *label=uiLabel(item.label,101);
      uiText(u+(104-uiWidth(label))/2,v+55,white,label);
    }
  }
  if(!click) uiText(x+45,y+342,white,"Рекомендуем");
  // Use only live shortcuts. The current document may have been recycled
  // and a session may have just started without any recent apps.
  int folder=cwd>=0 && cwd<COUNT && !hidden(cwd) ? cwd : INBOX;
  for(int i=0;i<2;i++) {
    int a=recent[i],v=y+374+58*i;
    if(a>=0) {
      if(startRow(x+29,v,a,title[a],"Недавно открыто",0,click)) return;
    } else {
      int f=idByName(ROOT,i ? "Изображения" : "Документы");
      if(f>=0 && f!=folder && nodes[f].type==DIR && !hidden(f)) {
        if(startRow(x+29,v,BUILTIN+f,nodes[f].name,"Папка",0,click)) return;
      } else {
        a=i ? (recent[0]==SET ? VIEW : SET) : HOME;
        if(startRow(x+29,v,a,title[a],"Приложение",0,click)) return;
      }
    }
  }
  if(file>=0 && file<COUNT && nodes[file].type==TXT && !hidden(file))
    if(startRow(x+349,y+374,BUILTIN+file,nodes[file].name,"Текстовый документ",0,click)) return;
  if(nodes[folder].type==DIR && !hidden(folder))
    startRow(x+349,y+432,BUILTIN+folder,folder==INBOX ? "Загрузки" : nodes[folder].name,
             "Папка",0,click);
}
static void startDirectory(int x,int y,int n,int click) {
  if(!n && !click) {
    char *message="Ничего не найдено";
    uiText(x+(START_W-uiWidth(message))/2,y+279,muted,message);
  }
  int first=choice/START_PAGE*START_PAGE;
  for(int i=0;i<START_PAGE && first+i<n;i++) {
    StartItem item=launchList[first+i];
    if(startRow(x+29+i%2*320,y+132+i/2*54,item.id,item.label,startDetail(item.id),
                !startHeader && choice==first+i,click)) return;
  }
  if(n<=START_PAGE) return;
  int end=first+START_PAGE;
  if(!click) {
    int u=uiText(x+258,y+99,muted,num(first/START_PAGE+1));
    u=uiText(u,y+99,muted," / ");
    uiText(u,y+99,muted,num((n+START_PAGE-1)/START_PAGE));
  }
  for(int i=0;i<2;i++) {
    if(i ? end>=n : !first) continue;
    int u=x+348+42*i;
    int over=hit(u,y+92,36,32);
    if(click) {
      if(over) { startPage(n,i ? 1 : -1); return; }
    } else {
      card(u,y+92,36,32,over ? light : panel);
      startChevron(u+(i ? 15 : 20),y+102,i ? 1 : -1);
    }
  }
}
static void startFooter(int x,int y,int click) {
  int account=hit(x+30,y+10,256,52),tasks=hit(x+388,y+14,178,42),power=hit(x+600,y+14,42,42);
  if(click) {
    if(account) launchId(START_LOCK);
    if(tasks) launchId(START_TASKS);
    if(power) launchId(START_POWER);
    return;
  }
  box(x,y,START_W-2,1,light);
  U footer=mix(ink,light,132);
  glass(x,y+1,START_W-2,68,16,footer,256);
  box(x,y+1,START_W-2,16,footer);
  if(account) card(x+30,y+10,256,52,panel);
  glass(x+43,y+16,38,38,19,mint,256);
  glass(x+56,y+22,12,12,6,ink,256);
  glass(x+51,y+36,22,12,6,ink,256);
  uiText(x+94,y+15,white,liveMode ? "Сеанс Live" : "Локальный сеанс");
  uiText(x+94,y+36,muted,"Заблокировать");
  if(tasks) card(x+388,y+14,178,42,panel);
  uiText(x+410,y+26,white,"Диспетчер задач");
  if(power) card(x+600,y+14,42,42,panel);
  for(int i=-10;i<=10;i++) for(int j=-10;j<=10;j++) {
    int d=i*i+j*j;
    if(d>=65 && d<=103 && (j>0 || i<-4 || i>4)) dot(x+621+i,y+36+j,white);
  }
  box(x+620,y+23,2,12,white);
}

static void launcher(int click) {
  int x=(W-START_W)/2, y=H-76-START_H;
  if(click && !hit(x,y,START_W,START_H)) {menu=0;return;}
  int n=startResults(),grid=startGrid();
  int toggle=hit(x+470,y+92,170,32);
  if(click) {
    if(hit(x+580,y+34,57,32)) {ru^=1;return;}
    if(*query && hit(x+536,y+34,34,32)) {resetSearch();return;}
    if(hit(x+30,y+27,620,46)) {
      int col=max(0,(mx-x-78+4)/9);
      queryPos=0;
      while(col-- && query[queryPos]) queryPos=step(query,queryPos);
      startHeader=0;
      return;
    }
    if(toggle) {startSwitch();return;}
  } else {
    surface(x,y,START_W,START_H,ink,1);
    startSearch(x+30,y+27);
    uiText(x+45,y+99,white,grid ? "Закреплённые" : *query ? "Результаты поиска" : "Все приложения");
    if(startHeader) card(x+468,y+90,174,36,mint);
    card(x+470,y+92,170,32,toggle ? light : panel);
    if(grid) {
      uiText(x+484,y+99,white,"Все приложения");
      startChevron(x+620,y+102,1);
    } else {
      startChevron(x+520,y+102,-1);
      uiText(x+535,y+99,white,"Назад");
    }
  }
  if(click && my>=y+518) {startFooter(x+1,y+518,1);return;}
  if(grid) startPinned(x,y,click);
  else startDirectory(x,y,n,click);
  if(!click) startFooter(x+1,y+518,0);
}
static void launcherClick(void){launcher(1);}
static void drawLauncher(void){launcher(0);}
