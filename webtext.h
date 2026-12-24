// The browser wraps normalized text when its viewport changes. The fixed-width
// helper retains the original byte format for non-resizable consumers.
enum {
  WEB_LIMIT = 48 * 1024,
  WEB_COLUMNS = 62,
  WEB_TEXT_CAP = WEB_LIMIT + WEB_LIMIT / WEB_COLUMNS + 1
};

static int webSpace(B c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static U webPrefix(const B *p, U n, const char *s) {
  U i = 0;
  for (; s[i]; i++) {
    if (i == n)
      return 0;
    int c = p[i];
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
    if (c != s[i])
      return 0;
  }
  return i;
}

static int webTagName(const B *p, U n, const char *name) {
  U i = webPrefix(p, n, name);
  return i && (i == n || p[i] == '>' || p[i] == '/' || webSpace(p[i]));
}

static U webTagEnd(const B *p, U n) {
  int quote = 0;
  for (U i = 0; i < n; i++) {
    if (quote) {
      if (p[i] == quote)
        quote = 0;
    } else if (p[i] == '\'' || p[i] == '"')
      quote = p[i];
    else if (p[i] == '>')
      return i + 1;
  }
  return n;
}

static U webTag(const B *p, U n, char *separator) {
  if (n < 2)
    return 0;
  if (webPrefix(p, n, "<!--")) {
    for (U i = 4; i + 2 < n; i++)
      if (p[i] == '-' && p[i + 1] == '-' && p[i + 2] == '>')
        return i + 3;
    return n;
  }
  int closing = p[1] == '/';
  U start = 1 + closing;
  if (start == n)
    return 0;
  int first = p[start] | 32;
  if ((first < 'a' || first > 'z') && p[1] != '!')
    return 0;
  U end = webTagEnd(p, n);
  const B *tag = p + start;
  U len = end - start;
  if (!closing) {
    static const char hidden[][7] = {"script", "style", "title"};
    for (U j = 0; j < sizeof hidden / sizeof *hidden; j++) {
      if (!webTagName(tag, len, hidden[j]))
        continue;
      for (U i = end; i + 2 < n; i++)
        if (p[i] == '<' && p[i + 1] == '/' &&
            webTagName(p + i + 2, n - i - 2, hidden[j]))
          return i + webTagEnd(p + i, n - i);
      return n;
    }
  }
  static const char blocks[][8] = {"br", "p", "div", "li", "tr", "h1", "h2", "h3",
                          "h4", "h5", "h6", "pre", "section"};
  for (U j = 0; j < sizeof blocks / sizeof *blocks; j++)
    if (webTagName(tag, len, blocks[j])) {
      *separator = '\n';
      break;
    }
  return end;
}

static void webExtract(char *out, const B *p, U n, int html, int wrap) {
  static const char entities[][6] = {"amp;", "lt;", "gt;", "quot;", "apos;",
                                   "#39;", "nbsp;"};
  const char decoded[] = "&<>\"'' ";
  char separator = 0;
  int col = 0;
  for (U i = 0; i < n;) {
    B c = p[i++];
    if (html && c == '<') {
      U skip = webTag(p + i - 1, n - i + 1, &separator);
      if (skip) {
        i += skip - 1;
        continue;
      }
    } else if (html && c == '&') {
      for (U j = 0; j < sizeof entities / sizeof *entities; j++) {
        U match = webPrefix(p + i, n - i, entities[j]);
        if (match) {
          c = decoded[j];
          i += match;
          break;
        }
      }
    }
    if (html && webSpace(c)) {
      if (!separator)
        separator = ' ';
      continue;
    }
    if (!html && c == '\r') {
      c = '\n';
      if (i < n && p[i] == '\n')
        i++;
    }
    if (c == '\t')
      c = ' ';
    if (separator && col) {
      if (separator == '\n' || (wrap && col == WEB_COLUMNS)) {
        *out++ = '\n';
        col = 0;
      } else {
        *out++ = ' ';
        col++;
      }
    }
    separator = 0;
    if (c != '\n' && wrap && col == WEB_COLUMNS) {
      *out++ = '\n';
      col = 0;
    }
    if (c >= 128 && c <= 244) {
      int bytes = c >= 240 ? 4 : c >= 224 ? 3 : c >= 194 ? 2 : 1;
      if (i < n && ((c == 208 && (p[i] == 129 || (p[i] >= 144 && p[i] <= 191))) ||
                    (c == 209 && ((p[i] >= 128 && p[i] <= 143) || p[i] == 145)))) {
        *out++ = c;
        c = p[i++];
      } else {
        for (int j = 1; j < bytes && i < n && (p[i] & 192) == 128; j++)
          i++;
        c = '?';
      }
    } else if ((c < 32 && c != '\n') || c >= 127)
      c = '?';
    *out++ = c;
    col = c == '\n' ? 0 : col + 1;
  }
  *out = 0;
}


static inline void webText(char *out, const B *p, U n, int html) {
  webExtract(out, p, n, html, 1);
}
