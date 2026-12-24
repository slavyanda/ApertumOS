static int form, formIndex;
static char typed[256];
static int namePos;
static void activateEntry(void);
#include "file_selection.h"
#include "file_commands.h"
static void prompt(int action) {
  notice = "";
  if (trashView ? action != 4 : (cwd == APPS || (action == 1 && cwd == INBOX)))
    return;
  if (action != 1 && !items)
    return;
  batchCount=0;
  if (action>=3 && !captureBatch(action==4)) return;
  formIndex = action == 1 ? -1 : focusList[selection];
  if (action != 1 && (formIndex <= 0 || formIndex >= INBOX))
    return;
  form = action;
  typed[0] = 0;
  if (batchCount>1) {
    copy(typed,"Выбрано элементов  ");
    copy(typed+length(typed),num(batchCount));
  } else if (action != 1)
    copy(typed, nodes[formIndex].name);
  namePos = length(typed);
}
static void formKey(int k, char c) {
  if (k == 1 || form == 5) {
    form = 0;
    return;
  }
  if (form <= 2) {
    if (c && length(typed) + (ru ? 2 : 1) > 255)
      notice = "Лимит имени 255 байт";
    else if (c || k == 14 || k == 83)
      notice = "";
    edit(typed, &namePos, sizeof typed, k, c, ru);
  }
  if (k != 28)
    return;
  if (form==3 || form==4) {
    if (!applyBatch(form==4))
      notice="Список изменился. Выберите файлы заново.";
    else
      notice=form==4 ? "Удалено навсегда" : "Перемещено в корзину";
    batchCount=0;
  } else if (form == 1) {
    if (create(cwd, typed, DIR) < 0) {
      notice = "Проверьте имя и свободное место";
      return;
    }
  } else if (formIndex <= 0 || formIndex >= INBOX || !nodes[formIndex].type ||
             nodes[formIndex].flags || nodes[formIndex].parent != cwd) {
    form = 0;
    return;
  } else if (form == 2) {
    if (!legal(typed) ||
        (idByName(cwd, typed) >= 0 && idByName(cwd, typed) != formIndex)) {
      notice = "Недопустимое или занятое имя";
      return;
    }
    copy(nodes[formIndex].name, typed);
  }
  form = 0;
  listDir();
}
static int createNoteFile(int dir) {
  if (dir == APPS || dir == INBOX || !directory(dir) || hidden(dir))
    dir = ROOT;
  char name[sizeof("note-4294967295.txt")] = "note-";
  int j = -1;
  for (int k = 1; k <= COUNT; k++) {
    // k is a positive 32-bit index. Keep the prefix across collisions.
    char *digits = num(k);
    int n = length(digits);
    memcpy(name + 5, digits, n);
    memcpy(name + 5 + n, ".txt", 5);
    if (idByName(dir, name) < 0) {
      j = create(dir, name, TXT);
      break;
    }
  }
  if (j >= 0) refreshList();
  else notify("Нет места для нового файла");
  return j;
}
static void newfile(void) {
  int j = createNoteFile(trashView ? ROOT : cwd);
  if (j >= 0) openText(j);
}
static void activateEntry() {
  if (!items)
    return;
  int i = focusList[selection];
  notice = "";
  if (trashView && fileCount()>1) {
    notice=restoreRange() ? "Восстановлено" : "Часть элементов осталась в корзине";
    listDir();
    return;
  }
  if (trashView) {
    notice = restore(i) ? "Восстановлено"
                        : "Имя занято или родительская папка в корзине";
    listDir();
    return;
  }
  if (nodes[i].type == DIR)
    visitFolder(i,0);
  else if (nodes[i].type == TXT)
    openText(i);
  else if (nodes[i].type == A4_STREAM)
    notice = "Большой файл. В терминале доступны stat, verify и cp";
  else if (nodes[i].type == BIN) {
#ifdef APERTUM_NATIVE
    if (nodes[i].size>=12 && !memcmp(files[i],"RIFF",4) && !memcmp(files[i]+8,"WAVE",4)) {
      audioOpen(i);
      return;
    }
#endif
    if (!showImage(i))
      notice = "Формат не поддерживается";
  } else if (okPkg(i))
    pkgView = i;
  else
    notice = "Ошибка пакета";
}
static void packageAction(int k) {
  int i = pkgView;
  if (k == 1 || i < 0 || !okPkg(i)) {
    pkgView = -1;
    return;
  }
  if (nodes[i].type == PKG && k == 28) {
    if (installPkg(i)) {
      pkgView = installed(((Package *)files[i])->id);
      notice = "Установлено";
    } else
      notice = "Ошибка установки";
  } else if (nodes[i].type == APP) {
    if (k == 28) {
      if (spawn(i))
        pkgView = -1;
      else
        notice = "Лимит процессов";
    }
    if (k == 83) {
      notice = removePkg(i) ? "Удалено" : "Ошибка удаления";
      pkgView = -1;
    }
  }
}
static void fileRename(void);
static void fileKey(int k, char c) {
  if (form) {
    formKey(k, c);
    return;
  }
  if (pkgView >= 0) {
    packageAction(k);
    return;
  }
  notice = "";
  if (c == 'i' && items) {
    form = 5;
    formIndex = focusList[selection];
    return;
  }
  if (c == 'b' || (trashView && k == 14)) {
    visitFolder(cwd,!trashView);
    return;
  }
  if (trashView && k == 83) {
    prompt(4);
    return;
  }
  if (trashView && c)
    return;
  if (c == 'm')
    prompt(1);
  if (c == 'r')
    fileRename();
  if (k == 83)
    prompt(3);
  if (c == 'n')
    newfile();
  if (k == 72 || k == 80 || k == 73 || k == 81) {
    int by=k==72 ? -1 : k==80 ? 1 : k==73 ? -FILE_ROWS : FILE_ROWS;
    if (k==73 || k==81) fileSetFirst(fileViewport()+by);
    fileNavigate(selection+by,0);
  }
  if (k == 14 && cwd != ROOT)
    visitFolder(nodes[cwd].parent,0);
  if (k == 28)
    activateEntry();
}
static void fileRename(void) {
  if (!items || trashView || fileCount()!=1 || !removableFile(focusList[selection],0))
    notice="Выберите один незащищённый файл или папку";
  else prompt(2);
}

static int fileShortcut(int k, int ctrl, int shift, int alt, int super) {
  fileClickId=-1;
  if (super || form || pkgView>=0 || menu) return 0;
  if (!alt && k==79) { fileNavigate(items-1,shift); return 1; }
  if (alt && !ctrl) {
    if (k==75 || k==77) traverseFolders(k==75 ? -1 : 1);
    else if (k==72) fileKey(14,0);
    else if (k==28) fileKey(0,'i');
    else return 0;
  } else if (ctrl && !alt) {
    if (k==30) fileSelectAll();
    else if (k==46 || k==45) stageFiles(k==45);
    else if (k==47) pasteFiles();
    else if (k==49 && shift) prompt(1);
    else return 0;
  } else if (shift && (k==72 || k==80 || k==73 || k==81)) {
    extendRange(selection+(k==72 ? -1 : k==80 ? 1 : k==73 ? -FILE_ROWS : FILE_ROWS));
  } else if (k==60 && !alt && !ctrl) fileRename();
  else return 0;
  return 1;
}

// Popup coordinates and the selected files refer to the current view only.
enum { FILE_ACTIONS=40 };
static int fileMenuBlank;
static void fileContext(int id) {
  openapp(id);
  if (form || pkgView>=0) return;
  Window t=win[FILES];
  int w=t.full ? W : t.w, h=t.full ? workHeight : t.h;
  int x=(t.full ? 0 : t.x)+28+(w-640)/2+(w>=800 ? 80 : 0);
  int y=(t.full ? 0 : t.y)+66+(h-420)/2+52;
  if (!hit(x,y,570,FILE_ROWS*36)) return;
  int row=fileViewport()+(my-y)/36;
  fileMenuBlank=row>=items;
  if (fileMenuBlank && trashView) return;
  if (!fileMenuBlank && (row<fileFirst() || row>fileLast())) {
    clearRange();
    selection=row;
  }
  fileClickId=-1;
  px=clamp(mx,4,W-262);
  py=clamp(my,4,dockY-272);
  popup=FILE_ACTIONS;
}

static void fileMenu(int click) {
  enum { OPEN, COPY, CUT, PASTE, RENAME, DELETE_ENTRY, INFO, FOLDER, NEW_FILE, RESTORE };
  static char *labels[]={"Открыть","Копировать","Вырезать","Вставить",
                        "Переименовать","Удалить","Свойства","Новая папка",
                        "Новый файл","Восстановить"};
  static char *keys[]={"Enter","Ctrl+C","Ctrl+X","Ctrl+V","F2","Del",
                      "Alt+Enter","Ctrl+Shift+N","N","Enter"};
  static int normal[]={OPEN,COPY,CUT,PASTE,RENAME,DELETE_ENTRY,INFO};
  static int empty[]={FOLDER,NEW_FILE,PASTE};
  static int trash[]={RESTORE,DELETE_ENTRY,INFO};
  int *commands=trashView ? trash : fileMenuBlank ? empty : normal;
  int n=commands==normal ? 7 : 3;
  if (!click) surface(px,py,258,16+n*36,panel,1);
  else popup=0;
  for (int i=0;i<n;i++) {
    int y=py+8+36*i, action=commands[i];
    int over=hit(px+7,y,244,36);
    int enabled=(action!=PASTE || fileClipboard.count) &&
                (action!=RENAME || (fileCount()==1 && removableFile(focusList[selection],0))) &&
                ((action!=FOLDER && action!=NEW_FILE) || (cwd!=APPS && cwd!=INBOX));
    if (!click) {
      if (over && enabled) card(px+7,y,244,36,light);
      uiText(px+16,y+9,enabled ? white : muted,labels[action]);
      uiText(px+242-uiWidth(keys[action]),y+9,muted,keys[action]);
    } else if (over && enabled) {
      if (action==OPEN || action==RESTORE) activateEntry();
      else if (action==COPY || action==CUT) stageFiles(action==CUT);
      else if (action==PASTE) pasteFiles();
      else if (action==RENAME) fileRename();
      else if (action==DELETE_ENTRY) fileKey(83,0);
      else if (action==INFO) fileKey(0,'i');
      else if (action==FOLDER) prompt(1);
      else if (action==NEW_FILE) newfile();
      return;
    }
  }
}

static void fileToolbar(int x,int y,int click) {
  for (int i=0;i<3;i++) {
    int u=x+38*i, over=hit(u,y,34,34);
    if (!click) {
      card(u,y,34,34,over ? light : ink);
      if (i==2) box(u+16,y+10,2,15,white);
      else box(u+9,y+16,16,2,white);
      for (int j=0;j<8;j++) {
        if (i==2) {
          box(u+16-j,y+9+j,2,2,white);
          box(u+16+j,y+9+j,2,2,white);
        } else {
          int a=i ? 24-j : 8+j;
          box(u+a,y+16-j,2,2,white);
          box(u+a,y+16+j,2,2,white);
        }
      }
    } else if (over) {
      if (i==2) fileKey(14,0);
      else traverseFolders(i ? 1 : -1);
      return;
    }
  }
  if (click) {
    if (hit(x+114,y,184,34)) visitFolder(ROOT,0);
    else if (hit(x+304,y,80,34)) {
      if (trashView) activateEntry();
      else newfile();
    } else if (hit(x+390,y,86,34)) prompt(trashView ? 4 : 1);
    else if (hit(x+482,y,88,34)) fileKey(0,'b');
    return;
  }
  card(x+114,y,184,34,hit(x+114,y,184,34) ? light : ink);
  char *folder=cwd==INBOX ? "Загрузки" : cwd==APPS ? "Программы"
               : cwd==ROOT ? "Главная" : nodes[cwd].name;
  if (trashView || cwd==ROOT) uiText(x+124,y+8,white,trashView ? "Корзина" : folder);
  else {
    uiText(x+124,y+8,muted,nodes[cwd].parent==ROOT ? "/ " : "../");
    uiText(x+154,y+8,white,uiLabel(folder,136));
  }
  button(x+304,y,80,trashView ? "Вернуть" : "+ Файл",1);
  button(x+390,y,86,trashView ? "Удалить" : "+ Папка",0);
  button(x+482,y,88,trashView ? "Назад" : "Корзина",trashView);
}

static void fileStatus(int x,int y,int click) {
  if (click) {
    if (hit(x+478,y,40,20)) fileKey(73,0);
    else if (hit(x+526,y,40,20)) fileKey(81,0);
    return;
  }
  if (*notice) uiText(x,y,muted,uiLabel(notice,470));
  else {
    uiText(uiText(x,y,muted,"Элементов   "),y,white,num(items));
    uiText(uiText(x+166,y,muted,"Выделено   "),y,white,num(fileCount()));
    if (fileClipboard.count)
      uiText(uiText(x+318,y,muted,"В буфере   "),y,white,num(fileClipboard.count));
  }
  if (items>FILE_ROWS) {
    txt(x+494,y,hit(x+478,y,40,20) ? mint : muted,"<");
    txt(x+542,y,hit(x+526,y,40,20) ? mint : muted,">");
  }
}

static void fileClick(int x, int y, int shift) {
  if (form == 5) {
    form = 0;
    return;
  }
  if (form) {
    if (hit(x, y + 187, 180, 34))
      formKey(28, 0);
    else if (hit(x + 205, y + 187, 160, 34))
      formKey(1, 0);
    return;
  }
  if (pkgView >= 0) {
    if (hit(x, y + 245, 214, 34))
      packageAction(28);
    else if (hit(x + 225, y + 245, 160, 34))
      packageAction(1);
    else if (hit(x + 398, y + 245, 170, 34) && nodes[pkgView].type == APP)
      packageAction(83);
    return;
  }
  if (my<y+44) fileToolbar(x,y,1);
  else if (my>=y+339) fileStatus(x,y+336,1);
  else if (shift && hit(x,y+52,570,FILE_ROWS*36)) {
    fileClickId=-1;
    int row=fileViewport()+(my-y-52)/36;
    if (row<items) extendRange(row);
  }
  else filePress(x,y);
}
static void fileIcon(int x,int y,int type) {
  if (type==DIR) {
    box(x,y+2,11,5,0xd78a1d);
    box(x,y+5,24,15,0xeea937);
    box(x+2,y+7,20,8,0xfff3d9);
    box(x,y+9,24,11,0xffcb50);
    box(x+1,y+9,22,1,0xffde8a);
    return;
  }
  U accent=type==APP || type==PKG ? 0x7758c6
           : type==BIN || type==A4_STREAM ? 0x008173 : 0x2870bd;
  box(x+3,y,13,22,accent);
  box(x+16,y+5,5,17,accent);
  box(x+4,y+1,11,20,0xf6fcff);
  box(x+15,y+6,5,15,0xf6fcff);
  for (int i=0;i<5;i++) box(x+15,y+1+i,i+1,1,0x92bceb);
  for (int i=0;i<3;i++) box(x+6,y+9+i*4,i==2 ? 8 : 12,2,accent);
}

static void explorer(int x, int y) {
  if (form == 5) {
    Node *node = &nodes[formIndex];
    txt(x, y, mint, trashView ? "Корзина   /   Свойства" : "Свойства");
    card(x, y + 36, 570, 146, ink);
    char *s = node->name;
    for (int row = 0; *s && row < 5; row++) {
      char part[121];
      int n = 0;
      for (int col = 0; col < 60 && s[n]; col++)
        n = step(s, n);
      memcpy(part, s, n);
      part[n] = 0;
      txt(x + 14, y + 47 + row * 25, white, part);
      s += n;
    }
    txt(x, y + 200, muted, "Папка");
    txt(x + 100, y + 200, white,
        node->parent == ROOT ? "/" : clipName(nodes[node->parent].name, 49));
    txt(x, y + 233, muted, "Имя");
    txt(txt(x + 100, y + 233, white, num(length(node->name))), y + 233, muted,
        " байт UTF-8");
    txt(x, y + 266, muted, "Размер");
    if (node->type == DIR)
      txt(x + 100, y + 266, white, "Папка");
#ifdef APERTUM_AFS4
    else if (node->type == A4_STREAM)
      txt(txt(x+100,y+266,white,decimal64(a4Now[formIndex].bytes)),y+266,muted," байт");
#endif
    else
      txt(txt(x + 100, y + 266, white, num(node->size)), y + 266, muted,
          " байт");
    button(x, y + 304, 170, "Esc   Назад", 1);
    return;
  }
  if (form) {
    txt(x, y + 25, mint,
        form == 1   ? "Новая папка"
        : form == 2 ? "Переименование"
        : form == 3 ? "Переместить в корзину?"
                    : "Удалить навсегда со всем содержимым?");
    if (form <= 2) {
      txt(x + 305, y + 25, mint, ru ? "RU  Alt+Shift" : "EN  Alt+Shift");
      txt(txt(x + 440, y + 25, muted, num(length(typed))), y + 25, muted,
          " / 255 Б");
    }
    card(x, y + 80, 555, 44, ink);
    int start = tailStart(typed, namePos, 54), col = 0;
    for (int i = start; i < namePos; i = step(typed, i))
      col++;
    txt(x + 10, y + 92, white, clipName(typed + start, 58));
    if (form <= 2)
      box(x + 10 + col * 9, y + 92, 2, 18, mint);
    txt(x, y + 141, muted, notice);
    button(x, y + 187, 180, "Enter   ОК", 1);
    button(x + 205, y + 187, 160, "Esc   Отмена", 0);
    return;
  }
  if (pkgView >= 0 && okPkg(pkgView)) {
    Package *p = (Package *)files[pkgView];
    int app = nodes[pkgView].type == APP;
    int ipc=a1HasIPC(p);
#ifdef APERTUM_NATIVE
    if (p->magic==APX_MAGIC) {
      ipc=!!(p->rights&AP_RIGHT_IPC);
      txt(x,y,mint,app?"УСТАНОВЛЕНО   /   APX1   x86-64":"УСТАНОВКА   /   APX1   x86-64");
    } else
#endif
      txt(x, y, mint, app ? "УСТАНОВЛЕНО   /   A1" : "УСТАНОВКА   /   A1");
    text(x, y + 32, white, p->name, 2);
    txt(x, y + 77, muted, p->author);
    txt(x + 245, y + 77, white, p->version);
    txt(txt(x + 402, y + 77, white, num(p->size)), y + 77, muted, " байт");
    char desc[62] = {0};
    memcpy(desc, p->description, 61);
    txt(x, y + 110, white, desc);
    if (length(p->description) > 61)
      txt(x, y + 130, white, p->description + 61);
    char *rights=ipc ? "Права   Окно, клавиатура и обмен сообщениями" :
                         "Права   Вывод в окно и ввод с клавиатуры в фокусе";
#ifdef APERTUM_NATIVE
    if (p->magic==APX_MAGIC) {
      if (p->rights&AP_RIGHT_DOCUMENT) rights="Права   Окно, ввод и один выбранный документ";
      if (p->rights&AP_RIGHT_CHANNEL) rights="Права   Окно, клавиатура и канал по команде link";
      if (p->rights&AP_RIGHT_STATE) rights="Права   Окно, клавиатура и личные данные программы";
      if (p->rights&AP_RIGHT_GRAPHICS) rights="Права   Окно, ввод и графическая поверхность";
    }
#endif
    txt(x, y + 166, muted, rights);
    char *sig="CRC проверена. Цифровой подписи нет.";
#ifdef APERTUM_NATIVE
    if (p->magic==APX_MAGIC)
      sig=apxPolicy.mode==APS_PINNED?"Проверка ключа APX1 при установке и запуске.":
                                   "Запуск APX1 закрыт. Нужен ключ администратора.";
    else if (p->size!=nodes[pkgView].size) sig="APS1. Подпись проверяется перед установкой и запуском.";
    else if (apsPolicy.mode!=APS_OPEN) sig="Запуск пакетов без подписи заблокирован.";
#endif
    txt(x,y+196,muted,sig);
    button(x, y + 245, 214, app ? "Enter   Запустить" : "Enter   Установить",
           1);
    button(x + 225, y + 245, 160, "Esc   Назад", 0);
    if (app)
      button(x + 398, y + 245, 170, "Del   Удалить", 0);
    txt(x, y + 302, mint, notice);
    return;
  }
  fileToolbar(x,y,0);
  if (!items)
    uiText(x, y + 80, muted, trashView ? "Корзина пуста" : "Папка пуста");
  int first = fileViewport();
  for (int i = 0; i < FILE_ROWS && first + i < items; i++) {
    int row = first + i, j = focusList[row], v = y + 52 + i * 36;
    Node *t = nodes + j;
    int marked=row>=fileFirst() && row<=fileLast();
    if(marked || hit(x,v,570,34)) card(x,v,570,34,marked?mint:light);
    fileIcon(x+10,v+6,t->type);
    uiText(x+46,v+8,marked?ink:white,uiLabel(t->name,358));
#ifdef APERTUM_AFS4
    if (t->type == A4_STREAM) {
      L size=a4Now[j].bytes;
      int shift=size < (1ULL<<20) ? 10 : size < (1ULL<<30) ? 20 : 30;
      txt(x+416,v+8,marked?ink:white,decimal64(size>>shift));
      txt(x+506,v+8,marked?ink:white,shift==10?"KiB":shift==20?"MiB":"GiB");
      continue;
    }
#endif
    uiText(x + 416, v + 8, marked ? ink : white,
        t->type == DIR   ? "Папка"
        : t->type == PKG ? "Пакет"
        : t->type == BIN ? "Байты"
        : t->type == APP ? "A1"
                         : "Текст");
    if (t->type != DIR)
      uiText(x + 506, v + 8, marked ? ink : white, num(t->size));
  }
  drawFileRange(x,y);
}

static char *places[]={"Главная","Документы","Загрузки","Изображения","Проекты","Программы","Корзина"};
static void placesPanel(int x,int y,int click){
  if(!click) card(x,y,148,338,ink);
  for(int i=0;i<7;i++){
    int j=i==0?ROOT:i==2?INBOX:i==5?APPS:i==6?-1:idByName(ROOT,places[i]);
    int v=y+9+45*i;
    if(j<0 && i!=6)continue;
    if(i>0 && i<6 && nodes[j].type!=DIR)continue;
    if(click){
      if(hit(x+6,v,136,34)){
        if(i==6){if(!trashView)fileKey(0,'b');}
        else visitFolder(j,0);
        return;
      }
    }else button(x+6,v,136,places[i],trashView?i==6:cwd==j);
  }
}
