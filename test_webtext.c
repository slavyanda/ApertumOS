/* Run: cc -std=c17 test_webtext.c -o /tmp/test_webtext && /tmp/test_webtext */
#include <assert.h>
#include <string.h>

typedef unsigned char B;
typedef unsigned int U;
#include "webtext.h"

int main(void) {
  char text[WEB_TEXT_CAP];
  const B html[] =
      "<title>Hidden</title><!-- hide --><DIV title='>'>Привет &amp; "
      "hello</DIV><script>1 < 3</SCRIPT><p>&lt;there&gt;<br>world</p>";
  webText(text, html, sizeof html - 1, 1);
  assert(strcmp(text, "Привет & hello\n<there>\nworld") == 0);

  const B plain[] = "<p>&amp;\r\nnext\n";
  webText(text, plain, sizeof plain - 1, 0);
  assert(strcmp(text, "<p>&amp;\nnext\n") == 0);

  const B partial[] = {'a', 208};
  webText(text, partial, sizeof partial, 1);
  assert(strcmp(text, "a?") == 0);

  B long_page[WEB_LIMIT];
  memset(long_page, 'X', sizeof long_page);
  webText(text, long_page, sizeof long_page, 0);
  assert(text[WEB_COLUMNS] == '\n');
  assert(strlen(text) == WEB_LIMIT + (WEB_LIMIT - 1) / WEB_COLUMNS);
}
