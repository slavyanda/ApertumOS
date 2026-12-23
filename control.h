enum { NONE, POWER, TASKS, OFF, RESTART, LOGOUT, FAILED, END_TASK };
enum { TASK_ROW = 18 };
int dialog, selected, waiting;
static void closeApp(int a) {
  if (a < 0 || a >= N)
    return;
  if (a>=APP_END) { releaseCopy(a); return; }
  if (a >= BUILTIN) {
    memset(proc + a, 0, sizeof(Process));
    title[a] = "A1";
  }
  if (a == CALC)
    calcInput('c');
  if (a == GAMES)
    newGame(game.mode);
  if (a == PAINT)
    drawing = 0;
  if (a == BROWSER)
    browserClose();
  if (a == FILES) {
    clearRange();
    form = 0;
    pkgView = -1;
  }
  drag = sizing = -1;
  win[a] = initialWindow(a);
  if (a == TIMER)
    elapsed = running = 0;
  if (a == NOTE)
    pos = 0;
  if (a == TERM) {
    memset(line, 0, sizeof line);
    memset(history, 0, sizeof history);
    memset(logbuf, 0, sizeof logbuf);
    memset(draft,0,sizeof draft);
    scrollRows = draftPos = cursor = hist = waiting = 0;
    indexh = -1;
    logline("Apertum shell Native 05   |   help");
  }
  releaseCopy(a);
}
void modal(int mode) {
  dialog = mode;
  menu = 0;
  drag = sizing = -1;
  selected = 0;
  for (int i = 0; i < N; i++)
    if (win[i].active) {
      selected = i;
      break;
    }
  if (mode == TASKS && front() >= 0)
    selected = front();
}
void endSession() {
  for (int i = N-1; i >= 0; i--)
    closeApp(i);
  memset(canvas, 0, PIXELS);
  undoReady = dirtyArt = 0;
  artStatus = "Новый рисунок";
  selectPicture(-1);
  memset(salt,0,sizeof salt);desk=0;recent[0]=recent[1]=-1;
  memset(pass, 0, sizeof pass);
  memset(first, 0, sizeof first);
  memset(input, 0, sizeof input);
  passlen = plen = firstlen = 0;
  error = "";
  modal(NONE);
  openapp(HOME);
}
void powerChoice(int i) {
  if (i == 0) {
    modal(NONE);
    lock = passlen ? 3 : 1;
  }
  if (i == 1)
    modal(LOGOUT);
  if (i == 2)
    modal(RESTART);
  if (i == 3)
    modal(OFF);
  if (i == 4)
    modal(TASKS);
}
void handleDialog(int k) {
  if (dialog == END_TASK) {
    if (k == 28 && win[selected].active) closeApp(selected);
    if (k == 28) modal(TASKS);
    if (k == 1) dialog = TASKS;
    return;
  }
  if (k == 1) {
    modal(NONE);
    return;
  }
  if (dialog == POWER) {
    if (k >= 2 && k <= 6)
      powerChoice(k - 2);
    return;
  }
  if (dialog == TASKS) {
    if (k == 72 || k == 80)
      for (int j = 0; j < N; j++) {
        selected = (selected + (k == 72 ? N - 1 : 1)) % N;
        if (win[selected].active)
          break;
      }
    if (win[selected].active) {
      if (k == 50) {
        if (owner[selected]==desk) win[selected].shown=0;
        visible[selected]=0;
        savedVisible &= ~(1<<selected);
      }
      if (k == 83) {
        dialog = END_TASK;
      }
      if (k == 28) {
        changeDesk(owner[selected]);
        openapp(selected);
        modal(NONE);
      }
    }
    return;
  }
  if (k != 28)
    return;
  if (dialog == LOGOUT) {
    endSession();
    return;
  }
  if (dialog == OFF || dialog == RESTART) {
    int off = dialog == OFF;
    modal(FAILED);
    if (syncVolume())
      machinePower(off);
  }
}
void dialogClick() {
  if (dialog == POWER) {
    for (int i = 0; i < 5; i++)
      if (hit(midX + 298, midY + 261 + i * 50, 428, 34))
        powerChoice(i);
  } else if (dialog == TASKS) {
    int row = 0;
    for (int i = 0; i < N; i++)
      if (win[i].active) {
        if (hit(midX + 195, midY + 244 + row * TASK_ROW, 634, TASK_ROW)) {
          selected = i;
          handleDialog(mx >= midX + 702 ? 83 : 28);
          return;
        }
        row++;
      }
  } else if (dialog != FAILED && hit(midX + 298, midY + 420, 202, 34)) {
    handleDialog(28);
    return;
  }
  if (dialog == TASKS ? hit(midX + 689, midY + 565, 139, 34)
                      : hit(midX + 524, midY + 536, 202, 34))
    handleDialog(1);
}
void drawDialog() {
  int left = dialog == TASKS ? 163 : 263, width = 1024 - 2 * left;
  card(midX + left, midY + 144, width, 475, ink);
  card(midX + left + 5, midY + 149, width - 10, 465, panel);
  char *labels[] = {"",
                    "Система",
                    "Диспетчер задач",
                    "Выключить?",
                    "Перезагрузить?",
                    "Завершить сеанс?",
                    "Ошибка питания", "Закрыть окно?"};
  text(midX + left + 32, midY + 172, white, labels[dialog], 2);
  if (dialog == POWER) {
    char *items[] = {"1   Блокировка", "2   Выход из сеанса",
                     "3   Перезагрузка", "4   Выключение",
                     "5   Диспетчер задач"};
    for (int i = 0; i < 5; i++)
      button(midX + 298, midY + 261 + 50 * i, 428, items[i], 0);
  } else if (dialog == TASKS) {
    int count = 0;
    txt(midX + 195, midY + 220, muted, "Имя");
    txt(midX + 422, midY + 220, muted, "PID");
    txt(midX + 494, midY + 220, muted, "Состояние");
    txt(midX + 610, midY + 220, muted, "Время");
    for (int i = 0; i < N; i++)
      if (win[i].active) {
        int y = 244 + TASK_ROW * count++, seconds = uptime - started[i];
        char stamp[] = "00:00:00";
        time2(stamp, seconds / 3600 % 100);
        time2(stamp + 3, seconds / 60 % 60);
        time2(stamp + 6, seconds % 60);
        U fg = i == selected ? ink : white;
        card(midX + 195, midY + y, 498, TASK_ROW - 1, i == selected ? mint : light);
        txt(midX + 204, midY + y + 1, fg, title[i]);
        txt(midX + 422, midY + y + 1, fg, i < BUILTIN || i>=APP_END ? "-" : num(proc[i].pid));
        txt(midX + 494, midY + y + 1, fg,
            i >= BUILTIN && i<APP_END && proc[i].halted                ? "Ошибка"
            : owner[i]!=desk ? (owner[i]==0?"Стол 1":owner[i]==1?"Стол 2":"Стол 3")
            : !win[i].shown                               ? "Свёрнуто"
            : i >= BUILTIN && i<APP_END && proc[i].wake > runtimeClock ? "Ожидание"
            : front() == i                                ? "В фокусе"
                                                          : "На экране");
        txt(midX + 610, midY + y + 1, fg, stamp);
        card(midX + 702, midY + y, 126, TASK_ROW - 1, light);
        txt(midX + 714, midY + y + 1, white, "Завершить");
      }
    if (!count) txt(midX + 195, midY + 295, white, "Нет открытых окон");
    if (count) txt(midX+195,midY+573,muted,"Enter  Открыть    M  Свернуть    Del  Закрыть");
    button(midX + 689, midY + 565, 139, "Esc   Назад", 0);
    return;
  } else {
    if (dialog == END_TASK) {
      txt(midX + 298, midY + 260, mint, title[selected]);
      txt(midX + 298, midY + 303, white, "Несохранённые данные могут пропасть.");
    } else if (liveMode && (dialog == RESTART || dialog == OFF)) {
      txt(midX + 298, midY + 281, 0xffcb98, "Файлы Live будут удалены из памяти.");
    } else txt(midX + 298, midY + 281, 0xffcb98,
        dialog == LOGOUT   ? (liveMode ? "Файлы остаются в RAM до перезапуска." : "Общие файлы сохранятся на диске.")
        : dialog == FAILED ? "Ошибка записи или управления питанием."
                           : "Файлы сохранятся. Блокировка сбросится.");
    if (dialog == LOGOUT)
      txt(midX + 298, midY + 319, white,
          "Пароль и состояние приложений будут сброшены.");
    if (dialog != FAILED)
      button(midX + 298, midY + 420, 202, "Enter   Подтвердить", 1);
  }
  button(midX + 524, midY + 536, 202, "Esc   Отмена", 0);
}
