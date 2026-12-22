// The same filtered list drives painting, keyboard focus and mouse dispatch.
static char query[49];
static int queryPos, choice, english, details;
static void resetSearch(void) {
  query[0] = 0;
  choice = queryPos = 0;
}
// Fold ASCII and Russian UTF-8 letters for case-insensitive search.
static int foldByte(const unsigned char *s, int i) {
  int c=s[i];
  if(c>='A' && c<='Z') return c+32;
  if(i && s[i-1]==0xd0 && c>=0x90 && c<=0x9f) return c+32;
  if(i && s[i-1]==0xd0 && c>=0xa0 && c<=0xaf) return c-32;
  // Uppercase Р–Я cross the UTF-8 lead-byte boundary when lowercased.
  if(c==0xd0 && s[i+1]>=0xa0 && s[i+1]<=0xaf) return 0xd1;
  if(i && s[i-1]==0xd0 && c>=0xa0 && c<=0xaf) return c-32;
  if(c==0xd0 && s[i+1]==0x81) return 0xd1;
  if(i && s[i-1]==0xd0 && c==0x81) return 0x91;
  return c;
}
static int containsText(char *s, char *part) {
  const unsigned char *a=(const unsigned char *)s,*b=(const unsigned char *)part;
  if(!*b) return 1;
  for(int i=0;a[i];i++){
    int j=0;
    while(a[i+j] && b[j] && foldByte(a,i+j)==foldByte(b,j)) j++;
    if(!b[j]) return 1;
  }
  return 0;
}
enum { ACTION=BUILTIN+COUNT };
static char *actions[]={"Задачи","Питание","Корзина","Блокировка"};
static char *terms[]={"диспетчер задач tasks","питание выключение power","корзина trash","блокировка пароль lock password"};
static int launchList[COUNT+BUILTIN+4];
static int results(int *ids) {
  static char *names[] = {"обзор система home overview", "файлы папки files",
    "блокнот текст заметки notes editor", "терминал консоль terminal shell",
    "настройки параметры оформление тема звук громкость мышь скорость экран обои settings appearance sound volume display video vga разрешение mouse speed theme", "секундомер таймер timer", "калькулятор calculator",
    "рисование рисунок пейнт paint", "галерея фото gallery", "игры games"};
  int count=0;
  for (int i=0;i<BUILTIN;i++)
    if (containsText(names[i],query)) ids[count++]=i;
  for(int j=0;j<COUNT;j++)
    if(nodes[j].parent==APPS && nodes[j].type==APP && !hidden(j) &&
       (containsText(nodes[j].name,query) || (okPkg(j) && containsText(((Package *)files[j])->name,query)))) ids[count++]=BUILTIN+j;
  if(*query){
    for(int i=0;i<4;i++)if(containsText(terms[i],query))ids[count++]=ACTION+i;
    for(int j=0;j<COUNT;j++)if(nodes[j].type && !hidden(j) &&
      !(nodes[j].parent==APPS && nodes[j].type==APP) &&
      containsText(nodes[j].name,query))ids[count++]=BUILTIN+j;
  }
  if(choice>=count) choice=0;
  return count;
}
static void launchId(int id) {
  if(id>=ACTION){
    menu=0;
    if(id==ACTION)modal(TASKS);
    if(id==ACTION+1)modal(POWER);
    if(id==ACTION+2){form=0;pkgView=-1;enterDir(ROOT);fileKey(0,'b');openapp(FILES);}
    if(id==ACTION+3)powerChoice(0);
    return;
  }
  if(id>=BUILTIN && nodes[id-BUILTIN].type!=APP){
    int j=id-BUILTIN;
    if(hidden(j))return;
    form=0;pkgView=-1;enterDir(nodes[j].parent);
    for(int i=0;i<items;i++)if(focusList[i]==j){
      selection=i;page=i/8;openapp(FILES);
      if(nodes[j].type==DIR||nodes[j].type==TXT)activateEntry();
      break;
    }
    return;
  }
  if(id<BUILTIN){
    if(id==SET){
      settingsPage=0;
      char *words[]={"оформление тема обои appearance theme","звук громкость sound volume","мышь скорость mouse speed","экран разрешение display video vga"};
      if(*query)for(int j=0;j<4;j++)if(containsText(words[j],query))settingsPage=j+1;
    }
    openapp(id);
  }
  else if(!spawn(id-BUILTIN)) {enterDir(APPS);openapp(FILES);}
}
static void launcherKey(int k,char c) {
  int n=results(launchList);
  if(k==1||k==88){menu=0;return;}
  if(k==65){english^=1;return;}
  if(k==28){if(n)launchId(launchList[choice]);return;}
  if(k==72||k==80||k==15||k==75||k==77){
    int d=k==72?-3:k==80?3:k==75?-1:1;
    if(n)choice=(choice+d+3*n)%n;
    return;
  }
  if(!queryPos && k>=2 && k<=11){openapp(k-2);return;}
  if(c>='A'&&c<='Z')c+='a'-'A';
  if(k==14||c){edit(query,&queryPos,sizeof query,k,c,!english);choice=0;}
}
static void launcher(int click){
  int x=12,y=H-658,n=results(launchList),base=choice/12*12;
  if(click && !hit(x,y,444,580)){menu=0;return;}
  if(!click){
    surface(x,y,444,580,ink,1);
    card(x+18,y+18,322,40,panel);
    int end=txt(x+31,y+29,queryPos?white:muted,queryPos?query+tailStart(query,queryPos,29):"Программы, файлы, действия");
    if(queryPos){box(end+2,y+29,2,18,mint); txt(x+318,y+29,white,"x");}
    button(x+350,y+21,76,english?"EN F7":"RU F7",0);
    txt(x+24,y+75,white,n?(*query?"Результаты":"Приложения"):"Ничего не найдено");
    if(n>12)button(x+278,y+67,148,"Далее",0);
  } else {
    if(hit(x+350,y+21,76,34)){english^=1;return;}
    if(hit(x+307,y+18,33,40)){resetSearch();return;}
    if(n>12 && hit(x+278,y+67,148,34)){choice=base+12<n?base+12:0;return;}
  }
  for(int j=0;j<12 && base+j<n;j++){
    int id=launchList[base+j],u=x+18+136*(j%3),v=y+105+76*(j/3);
    if(click){if(hit(u,v,134,74)){launchId(id);return;}continue;}
    if(hit(u,v,134,74)||base+j==choice)card(u,v,134,74,light);
    if(base+j==choice) box(u+45,v+71,44,2,mint);
    icon(id<BUILTIN?id:id>=ACTION?SET:nodes[id-BUILTIN].type==APP?BUILTIN:FILES,u+50,v+7);
    char *label=id>=ACTION?actions[id-ACTION]:id<BUILTIN?title[id]:clipName(nodes[id-BUILTIN].name,12);
    int len=0;for(int a=0;label[a];a=step(label,a))len++;
    txt(u+67-len*9/2,v+48,white,label);
  }
  if(!click){
    box(x+20,y+420,404,1,light);
    txt(x+24,y+433,muted,"Недавние");
    button(x+18,y+516,116,"Задачи",0);
    button(x+145,y+516,144,"Программы",0);
    button(x+300,y+516,126,"Питание",0);
  }
  for(int i=0;i<2;i++)if(recent[i]>=0){
    int u=x+18+i*206;
    if(!click) button(u,y+460,198,title[recent[i]],0);
    else if(hit(u,y+460,198,34)){openapp(recent[i]);return;}
  }
  if(click){
    if(hit(x+18,y+516,116,34))modal(TASKS);
    if(hit(x+145,y+516,144,34)){form=0;pkgView=-1;enterDir(APPS);openapp(FILES);}
    if(hit(x+300,y+516,126,34))modal(POWER);
  }
}
static void launcherClick(void){launcher(1);}
static void drawLauncher(void){launcher(0);}
