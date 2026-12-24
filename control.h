enum { NONE, POWER, TASKS, OFF, RESTART, LOGOUT, FAILED, END_TASK, DISCARD_DRAFT };
int dialog, selected, waiting;
static void closeApp(int a) {
  if (a < 0 || a >= windowCount)
    return;
  leaveTab(a);
  if (a == selected) {
    selected = -1;
    if (dialog == END_TASK) dialog = TASKS;
  }
  if (a >= APP_END) {
    if (drag == a) drag = -1;
    if (sizing == a) sizing = -1;
    if (win[a].active) releaseCopy(a);
    return;
  }
  if (a >= BUILTIN) {
    releaseProcess(a);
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
    folderHistory=(FolderHistory){0};
    clearRange();
    form = 0;
    pkgView = -1;
  }
  drag = sizing = -1;
  win[a] = initialWindow(a);
  if (a == TIMER)
    elapsed = running = 0;
  if (a == NOTE) {
    pos = 0;
    note = (NotePicker){0};
  }
  if (a == TERM) {
    memset(line, 0, sizeof line);
    memset(history, 0, sizeof history);
    memset(logbuf, 0, sizeof logbuf);
    memset(draft,0,sizeof draft);
    scrollRows = draftPos = cursor = hist = waiting = 0;
    indexh = -1;
    logline("Apertum shell Native " NATIVE_VERSION "   |   help");
  }
  releaseCopy(a);
}
void modal(int mode);
#include "task_manager.h"

void modal(int mode) {
  resetShortcuts();
  if (filePressed) clearRange();
  dialog = mode;
  menu = 0;
  drag = sizing = -1;
  taskFirst = 0;
  selected = mode == TASKS ? front() : -1;
  if (mode == TASKS) taskList();
}
#ifdef APERTUM_NATIVE
static int anotherSession(void);
static void flowDropUser(int);
#endif
void endSession() {
  if (profiled() && !syncVolume()) { modal(FAILED); return; }
#ifdef APERTUM_ASYNC
  streamForget();
  recordedUid=-1;
  memset(&recordedView,0,sizeof recordedView);
#endif
#ifdef APERTUM_NATIVE
  flowDropUser(currentUid);
#endif
  svcSessionReset();
  fileClipboard.count=0;
  // Closing extra slots first prevents a promotion during logout.
  for (int i = windowCount - 1; i >= 0; i--)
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
  if (profiled()) accountLogout();
  else openapp(HOME);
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
  if (dialog==DISCARD_DRAFT) {
    if (k==28 && taskActive()) closeApp(selected);
    if (k==1 || k==28) modal(NONE);
    return;
  }
  if (dialog == END_TASK) {
    if (k == 28 && taskActive()) closeApp(selected);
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
    taskKey(k);
    return;
  }
  if (k != 28)
    return;
  if (dialog == LOGOUT) {
    endSession();
    return;
  }
  if (dialog == OFF || dialog == RESTART) {
#ifdef APERTUM_NATIVE
    if (anotherSession() && currentUid!=0) return;
#endif
    int off = dialog == OFF;
    modal(FAILED);
#ifdef APERTUM_ASYNC
    streamForget();
#endif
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
    if (hit(midX + 689, midY + 565, 139, 34)) handleDialog(1);
    else taskClick();
    return;
  } else if (dialog != FAILED && hit(midX + 298, midY + 420, 202, 34)) {
    handleDialog(28);
    return;
  }
  if (hit(midX + 524, midY + 536, 202, 34))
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
                    "Ошибка питания", "Закрыть окно?", "Закрыть черновик?"};
  text(midX + left + 32, midY + 172, white, labels[dialog], 2);
  if (dialog == POWER) {
    char *items[] = {"1   Блокировка", "2   Выход из сеанса",
                     "3   Перезагрузка", "4   Выключение",
                     "5   Диспетчер задач"};
    for (int i = 0; i < 5; i++)
      button(midX + 298, midY + 261 + 50 * i, 428, items[i], 0);
  } else if (dialog == TASKS) {
    drawTasks();
    return;
  } else {
    if (dialog==DISCARD_DRAFT) {
      txt(midX+298,midY+260,white,"Изменения в документе не сохранены.");
      txt(midX+298,midY+296,white,"Esc вернёт к редактированию.");
      txt(midX+298,midY+330,muted,"Чтобы сохранить, нажмите Ctrl+S в редакторе.");
    } else if (dialog == END_TASK) {
      if (taskActive()) taskLabel(midX + 298, midY + 260, mint, selected);
      txt(midX + 298, midY + 303, white, "Несохранённые данные могут пропасть.");
    } else if (liveMode && (dialog == RESTART || dialog == OFF)) {
      txt(midX + 298, midY + 281, 0xffcb98, "Файлы Live будут удалены из памяти.");
    } else txt(midX + 298, midY + 281, 0xffcb98,
        dialog == LOGOUT   ? (liveMode ? "Файлы остаются в RAM до перезапуска." : "Общие файлы сохранятся на диске.")
        : dialog == FAILED ? "Ошибка записи или управления питанием."
                           : "Файлы сохранятся. Блокировка сбросится.");
    if (dialog == LOGOUT)
      txt(midX + 298, midY + 319, white,
#ifdef APERTUM_NATIVE
          profiled()?"Окна закроются. Пароль сохранится.":
#endif
          "Пароль и состояние приложений будут сброшены.");
#ifdef APERTUM_NATIVE
    if (dialog==OFF || dialog==RESTART || dialog==LOGOUT)
      txt(midX+298,midY+357,white,"Несохранённые черновики будут потеряны.");
    if ((dialog==OFF || dialog==RESTART) && anotherSession())
      txt(midX+298,midY+319,white,currentUid?"Другие сеансы. Нужен администратор.":
          "Закроются и приостановленные сеансы.");
    if (!((dialog==OFF || dialog==RESTART) && anotherSession() && currentUid))
#endif
    if (dialog != FAILED)
      button(midX + 298, midY + 420, 202, dialog==DISCARD_DRAFT?"Enter   Закрыть":"Enter   Подтвердить", 1);
  }
  button(midX + 524, midY + 536, 202, "Esc   Отмена", 0);
}
