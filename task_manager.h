// The task list contains only active windows. Index it by visible task rank,
// never by a slot that might have been freed or reused.
enum { TASK_ROWS = 14, TASK_ROW = 22 };
static int taskFirst;

static int taskActive(void) {
  return selected >= 0 && selected < windowCount && win[selected].active;
}

static int taskAt(int rank) {
  for (int i = 0; i < windowCount; i++)
    if (win[i].active && !rank--) return i;
  return -1;
}

typedef struct { int total, rank; } TaskList;
static TaskList taskList(void) {
  TaskList t = {0, -1};
  for (int i = 0; i < windowCount; i++)
    if (win[i].active) {
      if (i == selected) t.rank = t.total;
      t.total++;
    }
  taskFirst = clamp(taskFirst, 0, max(0, t.total - TASK_ROWS));
  if (t.rank < 0 && t.total) {
    // A scheduled A1 program can finish while the dialog is open.
    t.rank = taskFirst;
    selected = taskAt(t.rank);
  }
  if (t.rank >= 0)
    taskFirst = clamp(taskFirst, t.rank - TASK_ROWS + 1, t.rank);
  return t;
}

static void taskMove(int rows) {
  TaskList t = taskList();
  if (!t.total) return;
  selected = taskAt(clamp(t.rank + rows, 0, t.total - 1));
  taskFirst = clamp(taskFirst + rows, 0, max(0, t.total - TASK_ROWS));
}

// A wheel event is navigation only. Never dispatch Enter or Delete here.
static int taskScroll(int rows) {
  if (!rows || dialog != TASKS || !hit(midX + 163, midY + 144, 698, 475))
    return 0;
  taskMove(clamp(rows, -TASK_ROWS, TASK_ROWS));
  return 1;
}

static int taskCanPause(void) {
  return selected >= BUILTIN && selected < APP_END && win[selected].active &&
         !proc[selected].halted;
}

static void taskKey(int k) {
  int active = taskActive();
  TaskList t = taskList();
  if (!t.total) return;
  if (k == 72 || k == 80)
    selected = taskAt((t.rank + (k == 72 ? t.total - 1 : 1)) % t.total);
  else if (k == 71 || k == 79)
    selected = taskAt(k == 71 ? 0 : t.total - 1);
  else if (k == 73 || k == 81)
    taskMove(k == 73 ? -TASK_ROWS : TASK_ROWS);
  else if (active && k == 57 && taskCanPause())
    toggleProcessPause(&proc[selected]);
  else if (active && k == 50) {
    if (win[selected].owner == desk) win[selected].shown = 0;
    win[selected].visible = win[selected].saved = 0;
  } else if (active && k == 83) {
    dialog = END_TASK;
  } else if (active && k == 28) {
    changeDesk(win[selected].owner);
    openapp(selected);
    modal(NONE);
  }
}

static void taskClick(void) {
  if (taskCanPause() && hit(midX + 474, midY + 565, 204, 34)) {
    taskKey(57);
    return;
  }
  TaskList t = taskList();
  if (taskFirst && hit(midX + 716, midY + 172, 52, 34)) {
    taskMove(-TASK_ROWS);
    return;
  }
  if (taskFirst + TASK_ROWS < t.total && hit(midX + 776, midY + 172, 52, 34)) {
    taskMove(TASK_ROWS);
    return;
  }
  if (!hit(midX + 195, midY + 244, 634, TASK_ROW * TASK_ROWS)) return;
  int i = taskAt(taskFirst + (my - midY - 244) / TASK_ROW);
  if (i >= 0) {
    selected = i;
    taskKey(mx >= midX + 702 ? 83 : 28);
  }
}

static void taskLabel(int x, int y, U fg, int i) {
  int width = 23;
  if (win[i].number) width -= 2 + length(num(win[i].number));
  int end = txt(x, y, fg, clipName(windowTitle(i), width));
  if (win[i].number)
    txt(txt(end, y, fg, " #"), y, fg, num(win[i].number));
}

static void drawTasks(void) {
  TaskList t = taskList();
  if (t.total > TASK_ROWS) {
    int end = txt(midX + 482, midY + 180, muted, num(taskFirst + 1));
    end = txt(end, midY + 180, muted, "-");
    end = txt(end, midY + 180, muted, num(min(taskFirst + TASK_ROWS, t.total)));
    end = txt(end, midY + 180, muted, " / ");
    txt(end, midY + 180, muted, num(t.total));
    if (taskFirst)
      button(midX + 716, midY + 172, 52, " <", 0);
    if (taskFirst + TASK_ROWS < t.total)
      button(midX + 776, midY + 172, 52, " >", 0);
  }
  txt(midX + 195, midY + 220, muted, "Имя");
  txt(midX + 422, midY + 220, muted, "PID");
  txt(midX + 494, midY + 220, muted, "Состояние");
  txt(midX + 610, midY + 220, muted, "Время");
  int focus = front(), row = -taskFirst;
  for (int i = 0; i < windowCount && row < TASK_ROWS; i++) {
    if (!win[i].active) continue;
    if (row < 0) { row++; continue; }
    int y = midY + 244 + TASK_ROW * row++, seconds = uptime - win[i].started;
    char stamp[] = "00:00:00";
    time2(stamp, seconds / 3600 % 100);
    time2(stamp + 3, seconds / 60 % 60);
    time2(stamp + 6, seconds % 60);
    U fg = i == selected ? ink : white;
    int process = i >= BUILTIN && i < APP_END;
    card(midX + 195, y, 498, TASK_ROW - 1, i == selected ? mint : light);
    taskLabel(midX + 204, y + 2, fg, i);
    txt(midX + 422, y + 2, fg, process ? num(proc[i].pid) : "-");
    txt(midX + 494, y + 2, fg,
        process && proc[i].halted ? "Ошибка"
        : process && proc[i].paused ? "Пауза"
        : win[i].owner != desk    ? (win[i].owner == 0 ? "Стол 1" : win[i].owner == 1 ? "Стол 2" : "Стол 3")
        : win[i].frame && !win[i].current ? "Вкладка"
        : !win[i].shown          ? "Свёрнуто"
        : process && proc[i].wake > runtimeClock ? "Ожидание"
        : focus == i             ? "В фокусе" : "На экране");
    txt(midX + 610, y + 2, fg, stamp);
    card(midX + 702, y, 126, TASK_ROW - 1, light);
    txt(midX + 714, y + 2, white, "Завершить");
  }
  if (!t.total) txt(midX + 195, midY + 295, white, "Нет открытых окон");
  else if (taskCanPause()) {
    txt(midX + 195, midY + 573, muted, "Enter Открыть   Del Закрыть");
    button(midX + 474, midY + 565, 204,
           proc[selected].paused ? "Пробел   Продолжить" : "Пробел   Пауза", 1);
  } else txt(midX + 195, midY + 573, muted, "Enter Открыть   M Свернуть   Del Закрыть   PgUp/PgDn");
  button(midX + 689, midY + 565, 139, "Esc   Назад", 0);
}
