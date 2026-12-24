#define WEB_HOME "about:home"
enum { WEB_STRIDE = 32 };
static struct {
  char url[520], page[WEB_TEXT_CAP], status[64];
  int cursor, home, top, rows, cols;
  // Retain the requested byte position across a sequence of resize events.
  // Cache every 32nd visual line rather than a full offset table per window.
  int anchor, anchorRow;
  unsigned short checkpoint[WEB_TEXT_CAP / WEB_STRIDE + 1];
} browser;
_Static_assert(WEB_TEXT_CAP <= 65535, "browser offsets must fit in a checkpoint");

static void browserStatus(const char *message) {
  int n = min(length(message), sizeof browser.status - 1);
  while (n && ((B)message[n] & 192) == 128) n--;
  memcpy(browser.status, message, n);
  browser.status[n] = 0;
}

#ifdef APERTUM_NATIVE
static int serviceWebPage(char *, const B *, U, int);
static int serviceWebReady(void);
#endif
static int browserReceive(const B *page, U size, int html) {
  browser.anchor = browser.top = browser.home = browser.cols = 0;
  browser.page[0] = 0;
  if (size > WEB_LIMIT) return 0;
#ifdef APERTUM_NATIVE
  if (!size || !serviceWebPage(browser.page,page,size,html)) return 0;
#else
  webExtract(browser.page, page, size, html, 0);
#endif
  return browser.page[0] != 0;
}

static int browserLoading(void) {
  return net.state > READY && net.kind == NET_PAGE;
}

static void browserHome(void) {
  static const char help[] =
    "ApertumOS   /   Краткое руководство\n"
    "\n"
    "1. Чтение страниц\n"
    "Прокрутите страницу колесом или потяните ползунок справа.\n"
    "Щелчок над или под ним перемещает на целую страницу.\n"
    "Стрелки вверх и вниз перемещают на одну строку.\n"
    "PgUp и PgDn листают текст по экрану.\n"
    "Home и End переходят к началу и концу страницы.\n"
    "\n"
    "2. Адресная строка\n"
    "Нажмите Ctrl+L и введите адрес, например http://example.com/\n"
    "Нажмите Enter или кнопку Открыть.\n"
    "Ctrl+Home и Ctrl+End перемещают курсор по адресу.\n"
    "Браузер выводит текст без картинок и сценариев.\n"
    "Кнопка Домой открывает эту справку без доступа к сети.\n"
    "\n"
    "3. Рабочий стол\n"
    "Нажмите Win и начните вводить название программы.\n"
    "Win+D скрывает окна и возвращает их на место.\n"
    "Для выделения ярлыков потяните мышью по свободному\n"
    "участку рабочего стола, удерживая левую кнопку.\n"
    "Win+Tab показывает окна и три рабочих стола.\n"
    "Alt+Tab переключает окна. Ctrl+Tab переключает вкладки.\n"
    "Win и стрелка влево или вправо ставят окно у края экрана.\n"
    "\n"
    "4. Работа с файлами\n"
    "Win+E открывает новое окно проводника.\n"
    "Один щелчок выделяет файл, два открывают его.\n"
    "Удерживайте левую кнопку и тяните от первой строки\n"
    "к последней, чтобы выделить группу файлов.\n"
    "Ctrl+C копирует файлы, Ctrl+X готовит их к перемещению.\n"
    "Откройте другую папку и нажмите Ctrl+V для вставки.\n"
    "\n"
    "5. Завершение работы\n"
    "Перед выключением сохраните открытые документы.\n"
    "В сеансе Live файлы хранятся в оперативной памяти\n"
    "и исчезнут после выключения или перезапуска.\n"
    "Откройте меню Пуск и выберите выключение.";
  if (browserLoading()) netEnd("Cancelled");
  copy(browser.url, WEB_HOME);
  browser.cursor = sizeof WEB_HOME - 1;
  // Built-in help is always available, including offline without NX.
  browser.anchor = browser.top = browser.cols = 0;
  webExtract(browser.page, (const B *)help, sizeof help-1, 0, 0);
  browser.home = 1;
  browserStatus("Справка доступна без сети");
}

static void browserClose(void) { browserHome(); }

static void browserGo(void) {
  if (eq(browser.url, WEB_HOME)) {
    browserHome();
    return;
  }
  if (browserLoading()) netEnd("Cancelled");
  browserReceive(0, 0, 0);
#ifdef APERTUM_NATIVE
  if (!serviceWebReady()) { browserStatus("Web service disabled"); return; }
#endif
  netStart(browser.url, NET_PAGE);
}

// Each row owns any trailing newline or wrapping space. Keep the original
// text unchanged so reflow never confuses soft breaks with real paragraphs.
static int browserNext(int start) {
  char *s = browser.page;
  int i = start, wrap = start;
  for (int col = 0; col < browser.cols && s[i] && s[i] != '\n'; col++) {
    if (s[i] == ' ') wrap = i + 1;
    i = step(s, i);
  }
  if (s[i] == ' ') i++;
  else if (s[i] && s[i] != '\n' && wrap > start) return wrap;
  return i + (s[i] == '\n');
}

static int browserRows(int height) { return max(1, (height - 178) / 21); }

static int browserTotal(int width) {
  int cols = clamp((width - 64) / 9, 1, MAX_WIDTH / 9);
  if (browser.cols == cols) return browser.rows;
  browser.cols = cols;
  browser.rows = browser.anchorRow = 0;
  for (int i = 0; browser.page[i]; i = browserNext(i)) {
    if (i <= browser.anchor) browser.anchorRow = browser.rows;
    if (browser.rows % WEB_STRIDE == 0)
      browser.checkpoint[browser.rows / WEB_STRIDE] = i;
    browser.rows++;
  }
  return browser.rows;
}

static int browserLine(int row) {
  if (!row) return 0;
  int pos = browser.checkpoint[row / WEB_STRIDE];
  for (int i = row % WEB_STRIDE; i; i--) pos = browserNext(pos);
  return pos;
}

static int browserViewport(int width, int height) {
  int last = max(0, browserTotal(width) - browserRows(height));
  browser.top = min(browser.anchorRow, last);
  return last;
}

static void browserSetTop(int pos, int width, int height) {
  int last = browserViewport(width, height);
  browser.top = browser.anchorRow = clamp(pos, 0, last);
  browser.anchor = browserLine(browser.top);
}

static void browserKey(int k, char c, int ctrl, int width, int height) {
  if (ctrl) {
    if (k == 38) browser.cursor = browser.url[0] = 0;
    if (k == 71) browser.cursor = 0;
    if (k == 79) browser.cursor = length(browser.url);
    return;
  }
  int rows = browserRows(height);
  int delta = k == 72 ? -1 : k == 80 ? 1 : k == 73 ? -rows : k == 81 ? rows : 0;
  if (k == 28) browserGo();
  else if (delta || k == 71 || k == 79) {
    int last = browserViewport(width, height);
    browserSetTop(k == 71 ? 0 : k == 79 ? last : browser.top + delta, width, height);
  } else edit(browser.url, &browser.cursor, sizeof browser.url, k, c, 0);
}

static void browserWindow(int x, int y, int w, int h, int click) {
  int addr = x + 84, field = w - 236, go = x + w - 144;
  int cols = (field - 20) / 9;
  int start = tailStart(browser.url, browser.cursor, cols - 1);
  if (click) {
    if (hit(x, y, 76, 34)) browserHome();
    else if (hit(go, y, 88, 34)) browserGo();
    else if (hit(addr, y, field, 34)) {
      browser.cursor = start;
      for (int col = (mx - addr - 6) / 9; col > 0 && browser.url[browser.cursor]; col--)
        browser.cursor = step(browser.url, browser.cursor);
    }
    return;
  }
  button(x, y, 76, "Домой", 0);
  card(addr, y, field, 34, ink);
  button(go, y, 88, "Открыть", 1);
  int end = start, column = 0;
  for (int i = 0; i < cols && browser.url[end]; i++) {
    column += end < browser.cursor;
    end = step(browser.url, end);
  }
  char address[sizeof browser.url];
  memcpy(address, browser.url + start, end - start);
  address[end - start] = 0;
  txt(addr + 10, y + 8, white, address);
  box(addr + 10 + 9 * column, y + 8, 2, 18, mint);
  txt(x, y + 46, mint, browser.status[0] ? browser.status : "Введите адрес и нажмите Enter");
  card(x - 10, y + 72, w - 44, h - 172, ink);
  browserViewport(w, h);
  int pos = browserLine(browser.top);
  int count = min(browserRows(h), browser.rows - browser.top);
  for (int row = 0; row < count; row++) {
    int next = browserNext(pos), stop = next;
    while (stop > pos && (browser.page[stop - 1] == '\n' || browser.page[stop - 1] == ' ')) stop--;
    char line[2 * (MAX_WIDTH / 9) + 1];
    memcpy(line, browser.page + pos, stop - pos);
    line[stop - pos] = 0;
    int heading = browser.home && (!pos || (line[0] >= '1' && line[0] <= '5' && line[1] == '.'));
    txt(x, y + 78 + row * 21, heading ? mint : white, line);
    pos = next;
  }
  int bottom = y + h - 96;
  txt(x, bottom, muted, "Ctrl+L Адрес   PgUp/PgDn   Home/End");
  if (count) {
    int right = txt(x + w - 192, bottom, muted, num(browser.top + count));
    right = txt(right, bottom, muted, " / ");
    txt(right, bottom, muted, num(browser.rows));
  }
}
