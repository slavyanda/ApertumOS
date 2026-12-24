// Desktop controls and session notifications.
#include "taskbar_layout.h"
#include "placement.h"
static char *events[5];
static int unread, hoverLift[APP_END];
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
  resetShortcuts();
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
  char *messages[] = {"Обои / Волна", "Обои / Лагуна", "Обои / Янтарь",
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
  Taskbar bar=taskbarLayout();
  for (int i = 0; i < windowCount; i++) {
    if (win[i].lift) {
      win[i].lift = still ? 0 : max(0, win[i].lift - 1);
      update = 1;
    }
    if (i>=APP_END) continue;
    int target =
        !still && !lock && !dialog && hit(barIconX(&bar,i),dockY,bar.cell,56)
            ? 2
            : 0;
    if (hoverLift[i] != target) {
      hoverLift[i] += target > hoverLift[i] ? 1 : -1;
      update = 1;
    }
  }
  return update;
}
static int settingsPage;
static char *categories[] = {"Система", "Персонализация", "Звук", "Мышь",
#ifdef APERTUM_NATIVE
  "Обновление"
#endif
};
enum { SETTINGS_PAGES=sizeof categories/sizeof *categories };
#ifdef APERTUM_NATIVE
static void apuPanelAction(int check);
static void apuPanelReset(void);
static void apuPanelDraw(int x,int y);
static void apuPanelClick(int x,int y);
static void audioOpen(int id) {
  if (!audioFile(id)) {
    notice=audioAvailable()?"Нужен PCM 16 бит, 8-48 кГц":"Нет звукового выхода";
    return;
  }
  openapp(SET);
  settingsPage=2;
}
#endif
static void settingsSelect(int page) {
  if (page<0 || page>=SETTINGS_PAGES) return;
  settingsPage=page;
#ifdef APERTUM_NATIVE
  if (page==4) apuPanelAction(0);
#endif
}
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
  for(int i=0;i<SETTINGS_PAGES;i++)button(x,y+72+44*i,150,categories[i],settingsPage==i);
  int u=x+164,v=y+4;
  text(u,v,white,categories[settingsPage],2);
  if(settingsPage==0){
    settingRow(u,v+48,"Об устройстве","Apertum OS  /  x86-64",-1);
    settingRow(u,v+114,"Экран","",-1);
    int end=txt(u+12,v+144,muted,num(W));
    end=txt(end,v+144,muted," x ");
    end=txt(end,v+144,muted,num(H));
    txt(end,v+144,muted,"   /   При запуске UEFI");
    settingRow(u,v+180,"Память при запуске","",-1);
    end=txt(u+12,v+210,muted,num(ram/256));
    txt(end,v+210,muted," МиБ");
  }
  if(settingsPage==1){
    txt(u,v+40,muted,"Цвет окон");
    char *pal[]={"Светлая","Тёмная","Хвоя"};
    for(int i=0;i<3;i++)button(u+138*i,v+64,132,pal[i],palette==i&&!autoTheme);
    settingRow(u,v+108,"Тема по времени","Авто  07:00 - 19:00",autoTheme);
    txt(u,v+178,muted,"Фон рабочего стола");
    char *walls[]={"Волна","Лагуна","Янтарь","Сияние","Дюны"};
    for(int i=0;i<5;i++)button(u+(i%3)*138,v+202+(i/3)*40,132,walls[i],wallNumber()==i);
    button(u,v+292,200,still?"Анимация  выкл":"Анимация  вкл",!still);
    button(u+208,v+292,204,solid?"Прозрачность  выкл":"Прозрачность  вкл",!solid);
  }
  if(settingsPage==2){
    if(audioAvailable()){
      settingRow(u,v+48,audioName(),"Громкость при следующем запуске",-1);
      card(u,v+124,320,10,light);
      box(u,v+124,volumePct*320/100,10,mint);
      txt(u+330,v+119,white,num(volumePct));
#ifdef APERTUM_NATIVE
      button(u,v+154,200,"Открыть файлы",0);
      button(u+210,v+154,202,"Остановить",playing);
      if (audioTitle[0]) {
        settingRow(u,v+201,clipName(audioTitle,40),playing?"Воспроизведение":"Остановлено",-1);
        int right=txt(u+248,v+231,muted,num(audioFrames/48));
        txt(right,v+231,muted," мс");
      } else settingRow(u,v+201,"Откройте WAV двойным щелчком","Или в F4 введите play имя.wav",-1);
      txt(u,v+276,muted,"PCM 16 бит, 8-48 кГц, моно или стерео");
#endif
    }else settingRow(u,v+48,"Аудиоустройство","Выход не обнаружен",-1);
  }
  if(settingsPage==3){
    settingRow(u,v+48,"Скорость указателя","Выберите скорость",-1);
    button(u,v+120,200,"Обычная",speed==1);
    button(u+208,v+120,200,"Быстрая",speed!=1);
#ifdef APERTUM_USER_MODE
    button(u,v+182,300,passlen?"Заблокировать":"Пароль сеанса",0);
    button(u,v+230,300,"Учётные записи",0);
#else
    button(u,v+182,300,passlen?"Заблокировать":"Задать пароль",0);
#endif
  }
#ifdef APERTUM_NATIVE
  if (settingsPage==4) apuPanelDraw(u,v);
  txt(x,y+300,muted,"1-5  Раздел");
#else
  txt(x,y+272,muted,"1-4  Раздел");
#endif
}
static void settingsClick(int x,int y) {
  for(int i=0;i<SETTINGS_PAGES;i++)if(hit(x,y+72+44*i,150,34)){settingsSelect(i);return;}
  int u=x+164,v=y+4;
  if(settingsPage==1){
    for(int i=0;i<3;i++)if(hit(u+138*i,v+64,132,34)){autoTheme=0;setPalette(i);}
    if(hit(u,v+108,414,58)) {
      if (!autoTheme) manualPalette=palette;
      autoTheme^=1;
      if (!autoTheme) setPalette(manualPalette);
    }
    for(int i=0;i<5;i++)if(hit(u+(i%3)*138,v+202+(i/3)*40,132,34))setWall(i);
    if(hit(u,v+292,200,34))still^=1;
    if(hit(u+208,v+292,204,34))solid^=1;
  }
#ifdef APERTUM_NATIVE
  if(settingsPage==4) apuPanelClick(u,v);
#endif
  if(settingsPage==2&&audioAvailable()){
    if(hit(u,v+116,320,28))audioVolume((mx-u)*100/319);
    if(hit(u,v+154,200,34))openapp(FILES);
    if(hit(u+210,v+154,202,34))audioStop();
  }
  if(settingsPage==3){
    if(hit(u,v+120,200,34))speed=1;
    if(hit(u+208,v+120,200,34))speed=2;
    if(hit(u,v+182,300,34))lock=passlen?3:1;
#ifdef APERTUM_USER_MODE
    if(hit(u,v+230,300,34))accountsOpen();
#endif
  }
}
#include "calendar.h"
static int calendarMonth=-1;
static void notifications(int click) {
  int x=W-408,y=dockY-606;
  int today=rtc(7),m=rtc(8),year=rtc(9);
  int current=m>=1 && m<=12 && year>=0 && year<=99 ? year*12+m-1 : -1;
  int month=calendarMonth<0 ? current : calendarMonth;
  if (click) {
    if (hit(x+253,y+12,116,34)) memset(events,0,sizeof events);
    else if (hit(x+163,y+267,98,34)) calendarMonth=-1;
    else if (hit(x+270,y+267,46,34) && month>0) calendarMonth=month-1;
    else if (hit(x+324,y+267,46,34) && month>=0 && month<1199) calendarMonth=month+1;
    else if (!hit(x,y,392,592)) popup=0;
    return;
  }
  surface(x,y,392,592,ink,1);
  uiText(x+22,y+20,white,"Центр уведомлений");
  button(x+253,y+12,116,"Очистить",0);
  if (!events[0]) uiText(x+105,y+136,muted,"Нет новых уведомлений");
  for (int i=0;i<5 && events[i];i++) {
    card(x+18,y+56+39*i,356,35,panel);
    uiText(x+30,y+64+39*i,white,uiLabel(events[i],332));
  }
  box(x+18,y+255,356,1,light);
  if (month<0) {
    uiText(x+22,y+275,muted,"Не удалось получить дату");
    return;
  }
  static const char *names[]={"Январь","Февраль","Март","Апрель","Май","Июнь",
      "Июль","Август","Сентябрь","Октябрь","Ноябрь","Декабрь"};
  static const char *week[]={"Пн","Вт","Ср","Чт","Пт","Сб","Вс"};
  int end=uiText(x+22,y+275,white,names[month%12]);
  uiText(end+8,y+275,white,num(2000+month/12));
  button(x+163,y+267,98,"Сегодня",0);
  button(x+270,y+267,46,"<",0);
  button(x+324,y+267,46,">",0);
  for (int i=0;i<7;i++)
    uiText(x+46+50*i-uiWidth(week[i])/2,y+318,muted,week[i]);
  int day=firstWeekday(month);
  for (int i=1;i<=monthLength(month);i++,day++) {
    int u=x+46+50*(day%7),v=y+355+38*(day/7),active=month==current && i==today;
    if (active) glass(u-17,v-8,34,34,17,mint,256);
    char *label=num(i);
    uiText(u-uiWidth(label)/2,v,active?ink:white,label);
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
  if (popup == 2) notifications(0);
}
static int shellClick(void) {
  if (popup == 2) { notifications(1); return 1; }
  if (popup == 1) {
    popup = 0;
    for (int i = 0; i < 6; i++)
      if (hit(px + 12, py + 12 + i * 44, 232, 34)) {
        if (i < 2) {
          form = 0;
          pkgView = -1;
          enterDir(ROOT);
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
        if (i == 4) {
          openLocal(SET);
          settingsPage=1;
        }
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
