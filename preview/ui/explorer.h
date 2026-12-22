static int form, formIndex;
static char typed[256];
static int nameRu, namePos;
static void prompt(int action) {
  notice = "";
  if (trashView ? action != 4 : (cwd == APPS || (action == 1 && cwd == INBOX)))
    return;
  if (action != 1 && !items)
    return;
  formIndex = action == 1 ? -1 : focusList[selection];
  if (action != 1 && (formIndex <= 0 || formIndex >= INBOX))
    return;
  form = action;
  typed[0] = 0;
  if (action != 1)
    copy(typed, nodes[formIndex].name);
  namePos = length(typed);
}
static void formKey(int k, char c) {
  if (k == 1 || form == 5) {
    form = 0;
    return;
  }
  if (form <= 2) {
    if (k == 65)
      nameRu ^= 1;
    if (c && length(typed) + (nameRu ? 2 : 1) > 255)
      notice = "Лимит имени 255 байт";
    else if (c || k == 14 || k == 83)
      notice = "";
    edit(typed, &namePos, sizeof typed, k, c, nameRu);
  }
  if (k != 28)
    return;
  if (form == 1) {
    if (create(cwd, typed, DIR) < 0) {
      notice = "Проверьте имя и свободное место";
      return;
    }
  } else if (form == 4) {
    if (trashView && formIndex > 0 && formIndex < INBOX &&
        nodes[formIndex].flags) {
      purge(formIndex);
      notice = "Удалено навсегда";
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
  } else {
    if (recycle(formIndex))
      notice = "Перемещено в корзину";
  }
  form = 0;
  listDir();
}
static void newfile() {
  if (trashView || cwd == APPS || cwd == INBOX)
    enterDir(guestHome());
  char name[40] = "note-";
  int j = -1;
  for (int k = 1; k <= COUNT; k++) {
    strlcpy(name, "note-", sizeof name);
    strlcat(name, num(k), sizeof name);
    strlcat(name, ".txt", sizeof name);
    if (idByName(cwd, name) < 0) {
      j = create(cwd, name, TXT);
      break;
    }
  }
  if (j >= 0) {
    listDir();
    openText(j);
  } else
    notice = "Нет места";
}
static void activateEntry() {
  if (!items)
    return;
  int i = focusList[selection];
  notice = "";
  if (trashView) {
    notice = restore(i) ? "Восстановлено"
                        : "Имя занято или родительская папка в корзине";
    listDir();
    return;
  }
  if (nodes[i].type == DIR)
    enterDir(i);
  else if(nodes[i].type==APP && okPkg(i)){
    if(!activatePackage(i))notice="Лимит процессов";
  }
  else if (nodes[i].type == TXT)
    openText(i);
  else if (nodes[i].type == BIN) {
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
      if (activatePackage(i))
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
static int lastItem=-1;
static L lastPress;
static void fileKey(int k, char c) {
  lastItem=-1;
  if(form==6){if(k==57||k==1||k==28)form=0;return;}
  if(!form&&pkgView<0){
    if(k==57&&items){formIndex=focusList[selection];form=nodes[formIndex].type==TXT?6:5;return;}
    if(c=='v'){fs.pad[5]=gridView();notice="";return;}
    if(k==75||k==77||k==72||k==80){
      selection+=k==75?-1:k==77?1:(k==72?-1:1)*(gridView()?4:1);
      notice="";listDir();return;
    }
  }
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
    if(nodes[focusList[selection]].type==APP&&okPkg(focusList[selection])){pkgView=focusList[selection];return;}
    form = 5;
    formIndex = focusList[selection];
    return;
  }
  if (c == 'b' || (trashView && k == 14)) {
    trashView ^= 1;
    selection = 0;
    listDir();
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
    prompt(2);
  if (k == 83)
    prompt(3);
  if (c == 'n')
    newfile();
  if (k == 73 || k == 81) {
    selection += k == 73 ? -8 : 8;
    listDir();
  }
  if (k == 14 && cwd != ROOT)
    enterDir(nodes[cwd].parent);
  if (k == 28)
    activateEntry();
}
static void fileClick(int x, int y) {
  if(form==6){if(hit(x+478,y,92,34))form=0;return;}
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
  if(hit(x+361,y,83,34)){fileKey(0,'v');return;}
  if(!trashView&&hit(x+256,y,96,34)){openapp(TERM);return;}
  if (hit(x + 256, y, 96, 34))
    fileKey(0, 'b');
  else if (trashView && hit(x + 74, y, 174, 34)) {
    if (hit(x + 74, y, 84, 34))
      fileKey(28, 0);
    else if (hit(x + 160, y, 88, 34))
      fileKey(83, 0);
  } else if (hit(x + 160, y, 88, 34))
    prompt(1);
  else if (hit(x, y, 66, 34))
    fileKey(14, 0);
  else if (hit(x + 74, y, 84, 34))
    newfile();
  else if (hit(x + 454, y, 52, 34))
    fileKey(73, 0);
  else if (hit(x + 516, y, 54, 34))
    fileKey(81, 0);
  else
    for (int i = 0; i < 8 && page * 8 + i < items; i++)
      if(itemHit(x,y,i)){
        int row=page*8+i,j=focusList[row];
        notice="";
        if(!trashView && lastItem==j && row==selection && runtimeClock-lastPress<=52){
          lastItem=-1;activateEntry();
        }else{selection=row;lastItem=j;lastPress=runtimeClock;}
        return;
      }
}
static void explorer(int x, int y) {
  if(form==6){quickLook(x,y,formIndex);return;}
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
      txt(x + 305, y + 25, mint, nameRu ? "F7   RU" : "F7   EN");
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
    txt(x, y + 166, muted, "Права   Вывод в окно и ввод с клавиатуры в фокусе");
    txt(x, y + 196, 0xffcb98, "CRC проверена. Цифровой подписи нет.");
    button(x, y + 245, 214, app ? "Enter   Запустить" : "Enter   Установить",
           1);
    button(x + 225, y + 245, 160, "Esc   Назад", 0);
    if (app)
      button(x + 398, y + 245, 170, "Del   Удалить", 0);
    txt(x, y + 302, mint, notice);
    return;
  }
  button(x, y, 66, "Вверх", 0);
  button(x + 74, y, 84, trashView ? "Вернуть" : "+ Файл", 1);
  button(x + 160, y, 88, trashView ? "Удалить" : "+ Папка", 0);
  button(x + 256, y, 96, trashView ? "Назад" : "Терминал", trashView);
  button(x+361,y,83,gridView()?"Список":"Сетка",0);
  button(x+454,y,52,"<",0);
  button(x+516,y,54,">",0);
  if (!items)
    txt(x, y + 80, muted, trashView ? "Корзина пуста" : "Папка пуста");
  for (int i = 0; i < 8 && page * 8 + i < items; i++) {
    int row = page * 8 + i, j = focusList[row], v = y + 48 + i * 35;
    Node *t = nodes + j;
    if(gridView()){tile(x,y,row,t);continue;}
    if(row==selection || hit(x,v,570,33)) card(x,v,570,33,row==selection?mix(panel,mint,42):light);
    if(row==selection)glass(x+1,v+6,3,21,1,mint,256);
    if(t->type==DIR){
      glass(x+11,v+7,11,8,2,0x3572c6,256);glass(x+11,v+10,23,15,3,0x3384dc,256);
      glass(x+11,v+13,23,13,3,0x51b2fc,256);
    }else{
      glass(x+14,v+5,17,22,3,0x488eed,256);
      for(int l=0;l<3;l++)box(x+17,v+11+4*l,11-l*2,1,0xffffff);
    }
    txt(x+46,v+8,white,clipName(t->name,38));
    txt(x + 416, v + 8, muted,
        t->type == DIR   ? "Папка"
        : t->type == PKG ? "Пакет"
        : t->type == BIN ? "Байты"
        : t->type == APP ? "A1"
                         : "Текст");
    if (t->type != DIR)
      txt(x + 506, v + 8, muted, num(t->size));
  }
}

// The sidebar uses the same directories that the terminal resolves.
static void placesPanel(int x,int y,int click){
  char *labels[]={"Домашняя","Документы","Изображения","Проекты","Загрузки","Программы","Система /","Корзина"};
  int h=guestHome();
  int dirs[]={h,idByName(h,"Documents"),idByName(h,"Pictures"),idByName(h,"Projects"),INBOX,APPS,ROOT,-1};
  if(!click){
    card(x,y,148,328,ink);
    txt(txt(x+13,y+330,muted,"Всего   "),y+330,muted,num(items));
  }
  for(int i=0;i<8;i++){
    int j=dirs[i],v=y+6+39*i+(i>=6?7:0);
    int active=trashView?i==7:cwd==j;
    int exists=i==7||directory(j);
    if(click){
      if(hit(x+5,v,138,34)){
        notice="";
        if(i==7){if(!trashView)fileKey(0,'b');}
        else if(exists)enterDir(j);
        else notice="Папка переименована или удалена";
        return;
      }
    }else{
      if(i==6)box(x+14,v-6,120,1,light);
      if(active||hit(x+5,v,138,34))card(x+5,v,138,34,active?mix(ink,mint,38):light);
      if(active)glass(x+6,v+7,3,20,1,mint,256);
      txt(x+18,v+8,active?mint:exists?white:muted,labels[i]);
    }
  }
}
