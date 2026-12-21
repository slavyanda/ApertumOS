enum { NONE, POWER, TASKS, OFF, RESTART, LOGOUT, FAILED };
int dialog, selected, waiting, savedVisible;
static void closeApp(int a) {
  if (a < 0 || a >= N)
    return;
  if (a >= BUILTIN) {
    memset(proc + a, 0, sizeof(Process));
    title[a] = "A1";
  }
  if (a == FILES) {
    form = 0;
    pkgView = -1;
  }
  drag = -1;
  win[a] = (Window){130 + 41 * a, 124 + 26 * a, 0, 0, 0};
  if (a == TIMER)
    elapsed = running = 0;
  if (a == NOTE)
    pos = 0;
  if (a == TERM) {
    memset(line, 0, sizeof line);
    memset(history, 0, sizeof history);
    memset(logbuf, 0, sizeof logbuf);
    cursor = hist = waiting = 0;
    indexh = -1;
    logline("Apertum shell 0.5.0   |   help");
  }
}
void modal(int mode) {
  dialog = mode;
  menu = 0;
  drag = -1;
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
  for (int i = 0; i < N; i++)
    closeApp(i);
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
      if (k == 83) {
        closeApp(selected);
        modal(TASKS);
      }
      if (k == 28) {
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
      if (hit(298, 261 + i * 50, 428, 34))
        powerChoice(i);
  } else if (dialog == TASKS) {
    int row = 0;
    for (int i = 0; i < N; i++)
      if (win[i].active) {
        if (hit(195, 248 + row * 31, 634, 30)) {
          selected = i;
          handleDialog(mx >= 702 ? 83 : 28);
          return;
        }
        row++;
      }
  } else if (dialog != FAILED && hit(298, 420, 202, 34)) {
    handleDialog(28);
    return;
  }
  if (dialog == TASKS ? hit(689, 565, 139, 34) : hit(524, 536, 202, 34))
    modal(NONE);
}
void drawDialog() {
  int left = dialog == TASKS ? 163 : 263, width = 1024 - 2 * left;
  card(left, 144, width, 475, ink);
  card(left + 5, 149, width - 10, 465, panel);
  char *labels[] = {"",
                    "Система",
                    "Диспетчер задач",
                    "Выключить?",
                    "Перезагрузить?",
                    "Завершить сеанс?",
                    "Ошибка питания"};
  text(left + 32, 172, white, labels[dialog], 2);
  if (dialog == POWER) {
    char *items[] = {"1   Блокировка", "2   Выход из сеанса",
                     "3   Перезагрузка", "4   Выключение",
                     "5   Диспетчер задач"};
    for (int i = 0; i < 5; i++)
      button(298, 261 + 50 * i, 428, items[i], 0);
  } else if (dialog == TASKS) {
    int count = 0;
    txt(195, 220, muted, "Имя");
    txt(422, 220, muted, "PID");
    txt(494, 220, muted, "Состояние");
    txt(610, 220, muted, "Время");
    for (int i = 0; i < N; i++)
      if (win[i].active) {
        int y = 248 + 31 * count++, seconds = uptime - started[i];
        char stamp[] = "00:00:00";
        time2(stamp, seconds / 3600 % 100);
        time2(stamp + 3, seconds / 60 % 60);
        time2(stamp + 6, seconds % 60);
        U fg = i == selected ? ink : white;
        card(195, y, 498, 29, i == selected ? mint : light);
        txt(204, y + 5, fg, title[i]);
        txt(422, y + 5, fg, i < BUILTIN ? "-" : num(proc[i].pid));
        txt(494, y + 5, fg,
            i >= BUILTIN && proc[i].halted                ? "Ошибка"
            : !win[i].shown                               ? "Свёрнуто"
            : i >= BUILTIN && proc[i].wake > runtimeClock ? "Ожидание"
            : front() == i                                ? "В фокусе"
                                                          : "На экране");
        txt(610, y + 5, fg, stamp);
        card(702, y, 126, 29, light);
        txt(714, y + 5, white, "Завершить");
      }
    txt(195, 573, muted,
        selected >= BUILTIN
            ? "A1   64 KiB данных    Del   Завершить"
            : "Встроено в ядро     Enter   Открыть     Del   Закрыть");
    button(689, 565, 139, "Esc   Назад", 0);
    return;
  } else {
    txt(298, 281, 0xffcb98,
        dialog == LOGOUT   ? "Общие файлы сохранятся на диске."
        : dialog == FAILED ? "Ошибка записи или управления питанием."
                           : "Файлы сохранятся. Блокировка сбросится.");
    if (dialog == LOGOUT)
      txt(298, 319, white, "Пароль и состояние приложений будут сброшены.");
    if (dialog != FAILED)
      button(298, 420, 202, "Enter   Подтвердить", 1);
  }
  button(524, 536, 202, "Esc   Отмена", 0);
}
