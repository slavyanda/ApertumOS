static int form, formIndex;
static char typed[40];
static void prompt(int action) {
  notice = "";
  if (cwd == APPS || (action == 1 && cwd == INBOX))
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
}
static void formKey(int k, char c) {
  if (k == 1) {
    form = 0;
    return;
  }
  if (form != 3) {
    int n = length(typed);
    if (k == 14 && n)
      typed[n - 1] = 0;
    if (c > 32 && c != '/' && n < 39) {
      typed[n] = c;
      typed[n + 1] = 0;
    }
  }
  if (k != 28)
    return;
  if (form == 1) {
    if (create(cwd, typed, DIR) < 0) {
      notice = "Проверьте имя и свободное место";
      return;
    }
  } else if (formIndex <= 0 || formIndex >= INBOX || !nodes[formIndex].type ||
             nodes[formIndex].parent != cwd) {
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
    for (int i = 0; i < COUNT; i++)
      if (nodes[i].type && nodes[i].parent == formIndex) {
        notice = "Сначала очистите папку";
        return;
      }
    if (file == formIndex) {
      file = 0;
      pos = 0;
    }
    erase(formIndex);
  }
  form = 0;
  listDir();
}
static void newfile() {
  if (cwd == APPS || cwd == INBOX)
    enterDir(ROOT);
  char name[40] = "note-";
  int j = -1;
  for (int k = 1; k <= COUNT; k++) {
    copy(name + 5, num(k));
    copy(name + length(name), ".txt");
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
  if (nodes[i].type == DIR)
    enterDir(i);
  else if (nodes[i].type == TXT)
    openText(i);
  else if (nodes[i].type == BIN)
    notice = "Двоичный файл";
  else if (okPkg(i))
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
  if (hit(x + 160, y, 88, 34))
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
    for (int i = 0; i < 8 && page * 8 + i < items; i++)
      if (hit(x, y + 52 + i * 36, 570, 34)) {
        selection = page * 8 + i;
        activateEntry();
        return;
      }
}
static void explorer(int x, int y) {
  if (form) {
    txt(x, y + 25, mint,
        form == 1   ? "Новая папка"
        : form == 2 ? "Переименование"
                    : "Удалить без корзины?");
    card(x, y + 80, 555, 44, ink);
    txt(x + 10, y + 92, white, typed);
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
  button(x + 74, y, 84, "+ Файл", 1);
  button(x + 160, y, 88, "+ Папка", 0);
  char label[18] = {0};
  if (cwd != ROOT)
    memcpy(label, nodes[cwd].name, 17);
  txt(x + 256, y + 8, mint, cwd == ROOT ? "/" : label);
  button(x + 420, y, 70, "<", 0);
  button(x + 500, y, 70, ">", 0);
  if (!items)
    txt(x, y + 80, muted, "Папка пуста");
  for (int i = 0; i < 8 && page * 8 + i < items; i++) {
    int row = page * 8 + i, j = focusList[row], v = y + 52 + i * 36;
    Node *t = nodes + j;
    button(x, v, 570, t->name, row == selection);
    txt(x + 416, v + 8, row == selection ? ink : white,
        t->type == DIR   ? "Папка"
        : t->type == PKG ? "Пакет"
        : t->type == BIN ? "Байты"
        : t->type == APP ? "A1"
                         : "Текст");
    if (t->type != DIR)
      txt(x + 506, v + 8, row == selection ? ink : white, num(t->size));
  }
}
