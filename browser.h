#define WEB_HOME "http://example.com/"
static struct {
  char url[520], page[WEB_TEXT_CAP], status[64];
  int cursor;
  U top;
} browser;

static void browserStatus(const char *message) {
  int n = min(length(message), sizeof browser.status - 1);
  memcpy(browser.status, message, n);
  browser.status[n] = 0;
}

static int browserReceive(const B *page, U size, int html) {
  return webText(browser.page, sizeof browser.page, page, size, WEB_COLUMNS, html) != 0;
}

static int browserLoading(void) {
  return net.state > READY && net.kind == NET_PAGE;
}

static void browserClose(void) {
  if (browserLoading())
    netEnd("Cancelled");
  copy(browser.url, WEB_HOME);
  browser.cursor = sizeof WEB_HOME - 1;
  browser.top = 0;
  browser.page[0] = browser.status[0] = 0;
}

static void browserGo(void) {
  if (browserLoading())
    netEnd("Cancelled");
  browser.top = browser.page[0] = 0;
  netStart(browser.url, NET_PAGE);
}

static U browserLineEnd(U pos) {
  while (browser.page[pos] && browser.page[pos] != '\n')
    pos++;
  return pos;
}

static int browserRows(int height) { return (height - 178) / 21; }

static void browserKey(int k, char c, int ctrl, int height) {
  if (ctrl) {
    if (k == 38)
      browser.cursor = browser.url[0] = 0;
    return;
  }
  int rows = browserRows(height);
  int delta = k == 72 ? -1 : k == 80 ? 1 : k == 73 ? -rows : k == 81 ? rows : 0;
  if (k == 28)
    browserGo();
  else if (!delta)
    edit(browser.url, &browser.cursor, sizeof browser.url, k, c, 0);
  for (; delta > 0; delta--) {
    U end = browserLineEnd(browser.top);
    if (!browser.page[end] || !browser.page[end + 1])
      break;
    browser.top = end + 1;
  }
  for (; delta < 0 && browser.top; delta++) {
    browser.top--;
    while (browser.top && browser.page[browser.top - 1] != '\n')
      browser.top--;
  }
}

static void browserWindow(int x, int y, int w, int h, int click) {
  int field = w - 144, go = x + w - 108;
  if (click) {
    if (hit(go, y, 80, 34))
      browserGo();
    return;
  }
  card(x, y, field, 34, ink);
  button(go, y, 80, "Открыть", 1);
  int cols = (field - 20) / 9;
  int start = tailStart(browser.url, browser.cursor, cols - 1);
  int end = start, column = 0;
  for (int i = 0; i < cols && browser.url[end]; i++) {
    column += end < browser.cursor;
    end = step(browser.url, end);
  }
  char address[sizeof browser.url];
  memcpy(address, browser.url + start, end - start);
  address[end - start] = 0;
  txt(x + 10, y + 8, white, address);
  box(x + 10 + 9 * column, y + 8, 2, 18, mint);
  txt(x, y + 46, mint, browser.status[0] ? browser.status : "Введите адрес и нажмите Enter");
  card(x - 10, y + 72, w - 36, h - 172, ink);
  U pos = browser.top;
  for (int row = 0; row < browserRows(h) && browser.page[pos]; row++) {
    U end = browserLineEnd(pos);
    char line[2 * WEB_COLUMNS + 1];
    memcpy(line, browser.page + pos, end - pos);
    line[end - pos] = 0;
    txt(x, y + 78 + row * 21, white, line);
    pos = end + (browser.page[end] == '\n');
  }
  txt(x, y + h - 96, muted, "Ctrl+L Адрес   Стрелки / PgUp / PgDn Прокрутка");
}
