// Exercise the same parser, visual rows and controls used in Native windows.
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
enum { MAX_WIDTH = 3840, READY, NET_PAGE, ink, white, mint, muted };
static struct { int kind, state; } net;
static int mx, my, requests, cancelled;
static int min(int a, int b) { return a < b ? a : b; }
static int max(int a, int b) { return a > b ? a : b; }
static int clamp(int x, int a, int b) { return min(max(x, a), b); }
static int step(char *s, int i) { return i + 1 + ((B)s[i] >= 192); }
static int length(const char *s) { return (int)strlen(s); }
static int eq(char *a, char *b) { return strcmp(a, b) == 0; }
static void copy(char *a, const char *b) { strcpy(a, b); }
static int tailStart(char *s, int i, int n) {
  while (i && n-- > 0) i -= 1 + ((B)s[i-1] >= 128);
  return i;
}
static void netStart(char *url, int kind) {
  assert(strcmp(url, "http://example.com/") == 0);
  assert(kind == NET_PAGE);
  requests++;
  net.state = READY + 1;
  net.kind = kind;
}
static void netEnd(char *message) {
  assert(!strcmp(message, "Cancelled"));
  cancelled++;
  net.state = READY;
}
static int hit(int x, int y, int w, int h) {
  return mx >= x && mx < x + w && my >= y && my < y + h;
}
static char *num(int value) {
  static char s[32];
  snprintf(s, sizeof s, "%d", value);
  return s;
}
static int drawn, width, height;
static int txt(int x, int y, int color, const char *s) {
  assert(color == mint || color == white || color == muted);
  int end = x;
  for (; *s; s++) {
    if ((B)*s >= 192) {
      assert((B)*s == 208 || (B)*s == 209);
      s++;
      assert(((B)*s & 192) == 128);
    } else assert((B)*s >= 32 && (B)*s < 127);
    end += 9;
  }
  assert(end <= width - 26);
  assert(y + 18 <= height);
  if (y >= 144 && y < height - 34) drawn++;
  return end;
}
#define edit(s,p,n,k,c,r) ((void)(c), assert(!"Navigation should not edit the address"))
#define card(...) ((void)0)
#define box(x,y,w,h,fg) assert((x)+(w)<=width && (y)+(h)<=height && (fg)==mint)
#define button(...) ((void)0)
#include "webtext.h"
#include "browser.h"

static void frame(int w, int h) {
  drawn = 0;
  width = w;
  height = h;
  browserWindow(28, 66, w, h, 0);
  assert(drawn == min(browserRows(h), browserTotal(w)));
  assert(browser.top >= 0);
  assert(browser.top <= max(browserTotal(w) - browserRows(h), 0));
}

static void controls(void) {
  browserClose();
  frame(640, 420);
  assert(browser.home && browser.top == 0 && browser.rows == 38 && drawn == 11);
  assert(!requests && !cancelled);
  browserStatus("Справка доступна без подключения к сети");
  frame(640, 420);
  browserKey(81, 0, 0, 640, 420);
  assert(browser.top == 11);
  browserKey(72, 0, 0, 640, 420);
  assert(browser.top == 10);
  browserKey(80, 0, 0, 640, 420);
  assert(browser.top == 11);
  browserKey(73, 0, 0, 640, 420);
  assert(browser.top == 0);
  browserKey(79, 0, 0, 640, 420);
  assert(browser.top == 27);
  browserKey(81, 0, 0, 640, 420);
  assert(browser.top == 27);
  frame(1280, 744);
  assert(browser.top == 12);
  frame(MAX_WIDTH, 2104);
  assert(browser.top == 0 && drawn == 38);
  frame(640, 420);
  assert(browser.top == 27);
  browserKey(71, 0, 1, 640, 420);
  assert(browser.cursor == 0 && browser.top == 27);
  browserKey(79, 0, 1, 640, 420);
  assert(browser.cursor == 10 && browser.top == 27);
  browserKey(71, 0, 0, 640, 420);
  assert(browser.cursor == 10 && browser.top == 0);
  mx = 28 + 84 + 10 + 3 * 9;
  my = 75;
  browserWindow(28, 66, 640, 420, 1);
  assert(browser.cursor == 3);
  browserKey(38, 0, 1, 640, 420);
  assert(!browser.cursor && !browser.url[0]);
  copy(browser.url, "http://example.com/");
  browser.cursor = length(browser.url);
  browserKey(28, 0, 0, 640, 420);
  frame(640, 420);
  assert(!drawn && !browser.home && requests == 1);
  mx = 37;
  browserWindow(28, 66, 640, 420, 1);
  assert(browser.home && cancelled == 1);
  browserSetTop(INT_MAX, 640, 420);
  mx = 560;
  browserWindow(28, 66, 640, 420, 1);
  assert(browser.top == 0 && requests == 1);
}

static void reflow(void) {
  static B raw[WEB_LIMIT + 1];
  memset(raw, 'a', sizeof raw);
  assert(!browserReceive(raw, sizeof raw, 0));
  frame(640, 420);
  assert(!drawn);
  assert(browserReceive(raw, WEB_LIMIT, 0));
  frame(640, 420);
  assert(browser.cols == 64 && browser.rows == 768);
  assert(!strchr(browser.page, '\n'));
  browserSetTop(101, 640, 420);
  int anchor = browser.anchor;
  assert(anchor == 64 * 101);
  for (int w = 640; w <= MAX_WIDTH; w += 7) {
    frame(w, 420);
    assert(browser.rows == (WEB_LIMIT + browser.cols - 1) / browser.cols);
    assert(browser.top == anchor / browser.cols);
    assert(browser.anchor == anchor);
    assert(browserLine(browser.top) <= anchor && browserLine(browser.top + 1) > anchor);
  }
  frame(640, 420);
  assert(browser.top == 101);
  memset(raw, '\n', WEB_LIMIT);
  assert(browserReceive(raw, WEB_LIMIT, 0));
  assert(browserTotal(640) == WEB_LIMIT);
  for (int row = 0; row < WEB_LIMIT; row++) assert(browserLine(row) == row);
  browserSetTop(INT_MAX, 640, 420);
  frame(640, 420);
  assert(browser.top == WEB_LIMIT - 11);
  browserSetTop(INT_MIN, 640, 420);
  assert(browser.top == 0);
  const B html[] = "<p>Кириллица</p><p>вторая строка</p><script>hidden</script>";
  assert(browserReceive(html, sizeof html - 1, 1));
  assert(!strcmp(browser.page, "Кириллица\nвторая строка"));
  frame(640, 420);
  assert(drawn == 2);
  for (int i = 0; i < WEB_LIMIT; i += 2) {
    raw[i] = 208;
    raw[i+1] = 144;
  }
  assert(browserReceive(raw, WEB_LIMIT, 0));
  frame(MAX_WIDTH, 2104);
  assert(browserLine(1) == 2 * browser.cols);
  browserSetTop(INT_MAX, 640, 420);
  frame(640, 420);
  assert(browser.anchor == 2 * browser.cols * browser.top);
  memset(raw, 'a', 128);
  raw[10] = raw[79] = ' ';
  assert(browserReceive(raw, 128, 0));
  frame(640, 420);
  assert(browserLine(1) == 11 && browserLine(2) == 75);
  raw[64] = ' ';
  raw[65] = '\n';
  assert(browserReceive(raw, 128, 0));
  frame(640, 420);
  assert(browserLine(1) == 66 && browser.rows == 2);
}

int main(void) {
  controls();
  reflow();
  puts("PASS browser home, page navigation, resize anchors, 48 KiB, UTF-8 and HTML");
}
