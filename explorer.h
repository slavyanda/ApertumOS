static int form, formIndex;
static char typed[256];
static int nameRu, namePos;
static void activateEntry(void);
#include "file_selection.h"
static int batch[8], batchCount;
static void prompt(int action) {
  notice = "";
  if (trashView ? action != 4 : (cwd == APPS || (action == 1 && cwd == INBOX)))
    return;
  if (action != 1 && !items)
    return;
  batchCount=0;
  if (action>=3 && fileCount()>1) {
    for (int row=fileFirst();row<=fileLast() && row<items;row++) {
      int id=focusList[row];
      if (id<=0 || id>=INBOX || nodes[id].type==APP || batchCount==8) {
        notice="Исключите системные записи из выделения";
        return;
      }
      batch[batchCount++]=id;
    }
  }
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
  if (form>=3 && batchCount>1) {
    for (int i=0;i<batchCount;i++) {
      int entry=batch[i];
      if (form==4) purge(entry);
      else if (nodes[entry].parent==(U)cwd) recycle(entry);
    }
    notice=form==4 ? "Удалено навсегда" : "Перемещено в корзину";
  } else if (form == 1) {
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
    enterDir(ROOT);
  char name[sizeof("note-4294967295.txt")] = "note-";
  int j = -1;
  for (int k = 1; k <= COUNT; k++) {
    // k is a positive 32-bit index. Keep the prefix across collisions.
    char *digits = num(k);
    int n = length(digits);
    memcpy(name + 5, digits, n);
    memcpy(name + 5 + n, ".txt", 5);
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
  if (trashView && fileCount()>1) {
    int ok=1;
    for (int row=fileFirst();row<=fileLast() && row<items;row++)
      if (!restore(focusList[row])) ok=0;
    notice=ok ? "Восстановлено" : "Часть элементов осталась в корзине";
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
    enterDir(i);
  else if (nodes[i].type == TXT)
    openText(i);
  else if (nodes[i].type == A4_STREAM)
    notice = "Большой файл. В терминале доступны stat, verify и cp";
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
  if (k == 72 || k == 80 || k == 73 || k == 81) {
    selection += k == 72 ? -1 : k == 80 ? 1 : k == 73 ? -8 : 8;
    listDir();
  }
  if (k == 14 && cwd != ROOT)
    enterDir(nodes[cwd].parent);
  if (k == 28)
    activateEntry();
}
static void fileClick(int x, int y) {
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
  else if (hit(x + 420, y, 70, 34))
    fileKey(73, 0);
  else if (hit(x + 500, y, 70, 34))
    fileKey(81, 0);
  else
    filePress(x,y);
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
  button(x, y, 66, "..", 0);
  button(x + 74, y, 84, trashView ? "Вернуть" : "+ Файл", 1);
  button(x + 160, y, 88, trashView ? "Удалить" : "+ Папка", 0);
  button(x + 256, y, 96, trashView ? "Назад" : "Корзина", trashView);
  if (fileCount()==1) txt(x + 362, y + 8, mint,
      trashView     ? num(items)
      : cwd == ROOT ? "/"
                    : clipName(nodes[cwd].name, 6));
  button(x + 420, y, 70, "<", 0);
  button(x + 500, y, 70, ">", 0);
  if (!items)
    txt(x, y + 80, muted, trashView ? "Корзина пуста" : "Папка пуста");
  for (int i = 0; i < 8 && page * 8 + i < items; i++) {
    int row = page * 8 + i, j = focusList[row], v = y + 52 + i * 36;
    Node *t = nodes + j;
    int marked=row>=fileFirst() && row<=fileLast();
    if(marked || hit(x,v,570,34)) card(x,v,570,34,marked?mint:light);
    if(t->type==DIR){card(x+10,v+9,12,8,0xf2a524);card(x+10,v+12,24,15,0xffcb50);}else card(x+13,v+7,17,21,0x68aaf3);
    txt(x+46,v+8,marked?ink:white,clipName(t->name,38));
#ifdef APERTUM_AFS4
    if (t->type == A4_STREAM) {
      L size=a4Now[j].bytes;
      int shift=size < (1ULL<<20) ? 10 : size < (1ULL<<30) ? 20 : 30;
      txt(x+416,v+8,marked?ink:white,decimal64(size>>shift));
      txt(x+506,v+8,marked?ink:white,shift==10?"KiB":shift==20?"MiB":"GiB");
      continue;
    }
#endif
    txt(x + 416, v + 8, marked ? ink : white,
        t->type == DIR   ? "Папка"
        : t->type == PKG ? "Пакет"
        : t->type == BIN ? "Байты"
        : t->type == APP ? "A1"
                         : "Текст");
    if (t->type != DIR)
      txt(x + 506, v + 8, marked ? ink : white, num(t->size));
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
        else enterDir(j);
        return;
      }
    }else button(x+6,v,136,places[i],trashView?i==6:cwd==j);
  }
}
