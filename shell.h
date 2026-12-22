// Desktop controls and session notifications.
static char *events[5];
static void notify(char *message) {
  if (events[0] && eq(events[0], message)) {
    unread = popup != 2;
    return;
  }
  for (int i = 4; i > 0; i--)
    events[i] = events[i - 1];
  events[0] = message;
  unread = popup != 2;
}
static void toggleMenu(void) {
  popup = 0;
  menu ^= 1;
  resetSearch();
}
static void context(void) {
  menu = 0;
  popup = 1;
  px = min(mx, W - 266);
  py = min(my, dockY - 290);
}
static int wallNumber(void) { return background ? 2 + background : theme; }
static void setWall(int n) {
  background = n < 3 ? 0 : n - 2;
  if (!background)
    theme = n;
  landscape();
  char *messages[] = {"Обои / Озеро", "Обои / Лагуна", "Обои / Янтарь",
                      "Обои / Сияние", "Обои / Дюны"};
  notify(messages[n]);
}
static void setPalette(int n) {
  palette = n;
  colors();
  accent[0] = mint;
  char *messages[] = {"Тема / Светлая", "Тема / Тёмная", "Тема / Хвоя"};
  notify(messages[n]);
}
static int animate(void) {
  int update = 0;
  for (int i = 0; i < N; i++) {
    if (win[i].lift) {
      win[i].lift = still ? 0 : max(0, win[i].lift - 1);
      update = 1;
    }
    int target =
        !still && !lock && !dialog && dockHit(i)
            ? 6
            : 0;
    if (hoverLift[i] != target) {
      hoverLift[i] += target > hoverLift[i] ? 1 : -1;
      update = 1;
    }
  }
  return update;
}

static char *categories[] = {"Система", "Персонализация", "Звук", "Мышь", "Экран"};
static void settingRow(int x,int y,char *label,char *detail,int on) {
  card(x,y,414,58,light);
  txt(x+12,y+7,white,label);
  txt(x+12,y+30,muted,detail);
  if(on<0)return;
  glass(x+356,y+16,46,26,13,on?mint:muted,256);
  glass(x+(on?380:359),y+19,20,20,10,panel,256);
}
static void settings(int x,int y) {
  txt(x,y+5,white,"Параметры");
  txt(x,y+36,muted,"Apertum OS");
  for(int i=0;i<5;i++)button(x,y+72+44*i,150,categories[i],settingsPage==i);
  int u=x+164,v=y+4;
  text(u,v,white,categories[settingsPage],2);
  if(settingsPage==0){
    settingRow(u,v+48,"Об устройстве","Apertum OS  /  x86-64",-1);
    settingRow(u,v+114,"Экран","",-1);
    int res=txt(txt(u+12,v+146,white,num(W)),v+146,white," x ");
    int end=txt(res,v+146,white,num(H));
    txt(end+18,v+146,muted,vgaActive?"Apertum VGA":"UEFI GOP");
    settingRow(u,v+180,"Свободно при запуске","",-1);
    txt(txt(u+12,v+212,white,num(ram/256)),v+212,muted," МиБ");
    settingRow(u,v+246,"Сеанс guest",liveMode?"Live   Изменения хранятся в памяти":ioError?"Ошибка чтения AFS3":bootTransport==DISK_SATA?"SATA0  /  AHCI  /  AFS3":"Диск IDE   Файлы сохраняются",-1);
  }
  if(settingsPage==1){
    txt(u,v+40,muted,"Цвет окон");
    char *pal[]={"Светлая","Тёмная","Хвоя"};
    for(int i=0;i<3;i++)button(u+138*i,v+64,132,pal[i],palette==i&&!autoTheme);
    settingRow(u,v+108,"Тема по времени","Авто  07:00 - 19:00",autoTheme);
    txt(u,v+178,muted,"Фон рабочего стола");
    char *walls[]={"Озеро","Лагуна","Янтарь","Сияние","Дюны"};
    for(int i=0;i<5;i++)button(u+(i%3)*138,v+202+(i/3)*40,132,walls[i],wallNumber()==i);
    button(u,v+292,200,still?"Анимация  выкл":"Анимация  вкл",!still);
    button(u+208,v+292,204,solid?"Прозрачность  выкл":"Прозрачность  вкл",!solid);
  }
  if(settingsPage==2){
    if(busMaster){
      settingRow(u,v+48,"Громкость","Нажмите на шкалу для изменения",-1);
      card(u,v+124,320,10,light);
      box(u,v+124,volumePct*320/100,10,mint);
      txt(u+330,v+119,white,num(volumePct));
      button(u,v+154,200,"Проверить звук",0);
    }else settingRow(u,v+48,"Аудиоустройство","AC97 не обнаружено",-1);
  }
  if(settingsPage==3){
    settingRow(u,v+48,"Скорость указателя",tabBase?"USB Tablet   Координаты экрана":mouseReady?(mouseBytes==4?"PS/2   Колесо включено":"PS/2   Стандартный режим"):"Нет ответа от PS/2",-1);
    if(tabBase)txt(u,v+123,muted,"Скорость задаётся на компьютере");
    else button(u,v+120,200,"Обычная",speed==1);
    if(!tabBase)button(u+208,v+120,200,"Быстрая",speed!=1);
    txt(u,v+188,muted,"Прокрутка в файлах и терминале");
  }
  if(settingsPage==4)screenPage(u,v,0);
  button(x,y+293,150,"Сеанс   F10",0);
}
static void settingsClick(int x,int y) {
  if(hit(x,y+293,150,34)){lock=passlen?3:1;return;}
  for(int i=0;i<5;i++)if(hit(x,y+72+44*i,150,34)){settingsPage=i;return;}
  int u=x+164,v=y+4;
  if(settingsPage==1){
    for(int i=0;i<3;i++)if(hit(u+138*i,v+64,132,34)){autoTheme=0;setPalette(i);}
    if(hit(u,v+108,414,58))autoTheme^=1;
    for(int i=0;i<5;i++)if(hit(u+(i%3)*138,v+202+(i/3)*40,132,34))setWall(i);
    if(hit(u,v+292,200,34))still^=1;
    if(hit(u+208,v+292,204,34))solid^=1;
  }
  if(settingsPage==4){screenPage(u,v,1);return;}
  if(settingsPage==2&&busMaster){
    if(hit(u,v+116,320,28))playTone(clamp((mx-u)*100/319,0,100)-volumePct);
    if(hit(u,v+154,200,34))playTone(0);
  }
  if(settingsPage==3){
    if(!tabBase&&hit(u,v+120,200,34))speed=1;
    if(!tabBase&&hit(u+208,v+120,200,34))speed=2;

  }
}
static void drawShell(void) {

  if (popup == 1) {
    char *items[] = {"Новая заметка", "Новая папка",    "Терминал",
                     "Сменить обои",  "Персонализация", "Корзина"};
    surface(px, py, 256, 278, ink, 1);
    for (int i = 0; i < 6; i++)
      button(px + 12, py + 12 + i * 44, 232, items[i], 0);
  }
  if (popup == 2) {
    surface(midX + 616, 50, 394, 332, ink, 1);
    txt(midX + 638, 72, mint, "Центр уведомлений");
    button(midX + 875, 64, 116, "Очистить", 0);
    if (!events[0])
      txt(midX + 638, 135, muted, "Нет новых событий");
    for (int i = 0; i < 5 && events[i]; i++) {
      card(midX + 634, 112 + 50 * i, 358, 42, panel);
      txt(midX + 649, 124 + 50 * i, white, events[i]);
    }
  }
}
static int shellClick(void) {
  if (popup == 2) {
    if (hit(midX + 875, 64, 116, 34))
      memset(events, 0, sizeof events);
    else if (!hit(midX + 616, 50, 394, 332))
      popup = 0;
    return 1;
  }
  if (popup == 1) {
    popup = 0;
    for (int i = 0; i < 6; i++)
      if (hit(px + 12, py + 12 + i * 44, 232, 34)) {
        if (i < 2) {
          form = 0;
          pkgView = -1;
          enterDir(guestHome());
          if (!i)
            newfile();
          else {
            openapp(FILES);
            prompt(1);
          }
        }
        if (i == 2)
          openapp(TERM);
        if (i == 3)
          setWall((wallNumber() + 1) % 5);
        if (i == 4) {settingsPage=1;openapp(SET);}
        if (i == 5) {
          form = 0;
          pkgView = -1;
          trashView = 1;
          selection = 0;
          notice = "";
          listDir();
          openapp(FILES);
        }
      }
    return 1;
  }
  return 0;
}
