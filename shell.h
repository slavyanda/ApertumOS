// Desktop controls and session notifications.
static char *events[5];
static int unread, hoverLift[N];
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
  char *messages[] = {"Обои / Закат", "Обои / Лагуна", "Обои / Янтарь",
                      "Обои / Сияние", "Обои / Дюны"};
  notify(messages[n]);
}
static void setPalette(int n) {
  palette = n;
  colors();
  accent[0] = mint;
  char *messages[] = {"Тема / Полночь", "Тема / Сирень", "Тема / Хвоя"};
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
         !still && !lock && !dialog &&
                 hit(dockX + DOCK_APP_X + i * DOCK_APP_WIDTH, dockY, DOCK_APP_WIDTH, 64)
            ? 6
            : 0;
    if (hoverLift[i] != target) {
      hoverLift[i] += target > hoverLift[i] ? 1 : -1;
      update = 1;
    }
  }
  return update;
}
static void settings(int x, int y) {
  char *pal[] = {"Полночь", "Сирень", "Хвоя"};
  char *walls[] = {"Закат", "Лагуна", "Янтарь", "Сияние", "Дюны"};
  U samples[] = {0x78efdc, 0xe5b2ff, 0xffd18a};
  txt(x, y, mint, "Цвет окон    T");
  for (int i = 0; i < 3; i++) {
    int u = x + 196 * i;
    button(u, y + 28, 184, pal[i], palette == i);
    glass(u + 153, y + 37, 16, 16, 8, palette == i ? ink : samples[i], 256);
  }
  txt(x, y + 82, mint, "Обои рабочего стола    W");
  for (int i = 0; i < 5; i++)
    button(x + 117 * i, y + 110, 108, walls[i], wallNumber() == i);
  txt(x, y + 164, mint, "Эффекты");
  button(x, y + 192, 282,
         solid ? "G   Прозрачность   выкл" : "G   Прозрачность   вкл", !solid);
  button(x + 294, y + 192, 282,
         still ? "A   Анимация   выкл" : "A   Анимация   вкл", !still);
  txt(x, y + 246, mint, "Управление");
  button(x, y + 274, 282,
         speed == 1 ? "Мышь   /   обычная" : "Мышь   /   быстрая", 0);
  button(x + 294, y + 274, 282, passlen ? "Заблокировать" : "Задать пароль", 0);
  txt(x, y + 326, muted, "F11   Размер окна     ПКМ   Меню рабочего стола");
}
static void settingsClick(int x, int y) {
  for (int i = 0; i < 3; i++)
    if (hit(x + 196 * i, y + 28, 184, 34))
      setPalette(i);
  for (int i = 0; i < 5; i++)
    if (hit(x + 117 * i, y + 110, 108, 34))
      setWall(i);
  if (hit(x, y + 192, 282, 34))
    solid ^= 1;
  if (hit(x + 294, y + 192, 282, 34))
    still ^= 1;
  if (hit(x, y + 274, 282, 34))
    speed = 3 - speed;
  if (hit(x + 294, y + 274, 282, 34))
    lock = passlen ? 3 : 1;
}
static const int shortcuts[] = {FILES, NOTE, TERM, SET};
static void desktopIcons(void) {
  for (int i = 0; i < 4; i++) {
    int a = shortcuts[i], y = 72 + i * 100;
    int over = hit(18, y - 6, 116, 88);
    glass(18, y - 6, 116, 88, 16, ink, solid ? 256 : over ? 180 : 72);
    icon(a, 59, y + 5);
    int x = 76 - length(title[a]) * 9 / 4;
    txt(x + 1, y + 51, 0x101229, title[a]);
    txt(x, y + 50, white, title[a]);
  }
}
static void drawShell(void) {
  glass(midX + 530, 5, 163, 30, 15, light,
        solid                         ? 256
        : hit(midX + 530, 5, 163, 30) ? 245
                                      : 164);
  glass(midX + 543, 16, 8, 8, 4, unread ? mint : muted, 256);
  txt(midX + 563, 11, white, "Уведомления");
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
  if (hit(midX + 530, 5, 163, 30)) {
    popup = popup == 2 ? 0 : 2;
    menu = unread = 0;
    return 1;
  }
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
        if (i == 4)
          openapp(SET);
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
