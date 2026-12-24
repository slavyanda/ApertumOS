static void netReport(void) {
#ifdef APERTUM_VM
  if (nic && !svcNetEnabled()) { netLog("Network disabled. Use svc status net"); return; }
#endif
  netLog(phase[net.state]);
  if (!nic) {
    netLog("Enable Intel PRO/1000 or VirtIO Net");
    return;
  }
  if (vn.dev) netLog(ethernetLink() ? "VirtIO Net / link up" : "VirtIO Net / link down");
  else {
    char link[48];
    copy(link,intelName);
    copy(link+length(link),ethernetLink()?" / link up":" / cable unplugged");
    netLog(link);
  }
  netIP("IPv4  ", net.local);
  netIP("Mask  ", net.mask);
  netIP("Route ", net.router);
  netIP("DNS   ", net.dns);
  char row[60] = "TX ";
  copy(row + 3, num(sent));
  copy(row + length(row), "   RX ");
  copy(row + length(row), num(received));
  netLog(row);
  netLog("net test | get http://host/path | pkg online");
}
static void netStart(char *url, int kind) {
  char *error;
#ifdef APERTUM_VM
  if (!svcHttpEnabled()) { error="HTTP disabled. Use svc status http"; goto failed; }
#endif
  if (net.state != READY) {
    error = net.local ? "Busy: net cancel" : "Waiting for network: net";
    goto failed;
  }
  net.secure = starts((B *)url, "https://");
  if (!net.secure && !starts((B *)url, "http://")) {
    error = "Expected http:// or https://";
    goto failed;
  }
  char *s = url + (net.secure ? 8 : 7);
  int i = 0, part = 0;
  while (*s && *s != '/' && *s != '?' && *s != '#') {
    char c = *s++;
    if (i >= 126 || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '.' || c == '-'))
      goto invalid;
    if (c == '.') {
      if (!part)
        goto invalid;
      part = 0;
    } else if (++part > 63)
      goto invalid;
    net.host[i++] = c;
  }
  if (!part)
    goto invalid;
  net.host[i] = 0;
  i = 0;
  if (*s != '/')
    net.path[i++] = '/';
  for (; *s && *s != '#'; s++) {
    if (*s < 33 || *s > 126 || i >= sizeof net.path - 1)
      goto invalid;
    net.path[i++] = *s;
  }
  net.path[i] = 0;
  memset(&tcp, 0, sizeof tcp);
  tcp.seq = randomWord();
  net.sport = 49152 + (randomWord() & 16383);
  net.qid = randomWord() & 65535;
  if (!tcp.seq || (net.secure && !tlsStart())) {
    error = "No entropy or invalid RTC";
    goto failed;
  }
  net.port = net.secure ? 443 : 80;
  char *r = tcp.request;
  copy(r, "GET ");
  copy(r + 4, net.path);
  copy(r + length(r), " HTTP/1.1\r\nHost: ");
  copy(r + length(r), net.host);
  copy(r + length(r), "\r\nUser-Agent: ApertumOS/0.7.7.1\r\nAccept-Encoding: "
                      "identity\r\nConnection: close\r\n\r\n");
  tcp.requestLen = length(r);
  net.deadline = runtimeClock + 3000;
  net.kind = kind;
  if (kind == NET_PAGE)
    browserStatus("Loading...");
  netLog(net.host);
  route(net.dns, ARP_DNS);
  return;
invalid:
  error = "Invalid host or path";
failed:
  if (kind == NET_PAGE)
    browserStatus(error);
  netLog(error);
}
static int networkCommand(char *s) {
  if (eq(s, "net"))
    netReport();
  else if (eq(s, "net renew")) {
#ifdef APERTUM_VM
    if (!svcAdmin()) { netLog("Administrator required"); return 1; }
    if (!svcNetEnabled()) { netLog("Network disabled. Use svc status net"); return 1; }
#endif
    if (nic && net.state <= READY)
      startDhcp();
    else
      netReport();
  } else if (eq(s, "net cancel")) {
    if (net.state > READY)
      netEnd("Cancelled");
  } else if (eq(s, "net test"))
    netStart("http://example.com/", 0);
  else if (starts((B *)s, "get "))
    netStart(s + 4, 0);
  else if (eq(s, "pkg online")) {
    netLog("GitHub / slavyanda / ApertumOS");
    netLog("pkg fetch counter   |   pkg fetch dice");
    netLog("Downloads to /inbox. Installation is separate.");
  } else if (starts((B *)s, "pkg fetch ")) {
    for (int j = 0; j < 2; j++)
      if (eq(s + 10, catalog[j].id)) {
        if (net.state == READY)
          memcpy(net.expectedHash, catalog[j].hash, 32);
        netStart(catalog[j].url, j + 1);
        return 1;
      }
    if (starts((B *)s + 10, "https://") && net.state == READY) {
      char url[520];
      char *arg = s + 10;
      int i = 0;
      while (arg[i] && arg[i] != ' ' && i < 519) {
        url[i] = arg[i];
        i++;
      }
      url[i] = 0;
      if (arg[i] != ' ' || length(arg + i + 1) != 64) {
        netLog("pkg fetch HTTPS_URL SHA256");
        return 1;
      }
      for (int j = 0; j < 64; j++) {
        int c = arg[i + 1 + j], v = c >= '0' && c <= '9' ? c - '0'
                                    : (c | 32) >= 'a' && (c | 32) <= 'f'
                                        ? (c | 32) - 'a' + 10
                                        : -1;
        if (v < 0) {
          netLog("Invalid SHA-256");
          return 1;
        }
        if (j & 1)
          net.expectedHash[j / 2] |= v;
        else
          net.expectedHash[j / 2] = v << 4;
      }
      netStart(url, 3);
    } else
      netLog("Unknown ID or network busy: pkg online");
  } else
    return 0;
  return 1;
}

static void networkPanel(int click) {
  char *buttons[] = {"Проверить интернет", "Скачать Counter", "Скачать Dice",
                     "Подробнее в терминале"};
  char *commands[] = {"net test", "pkg fetch counter", "pkg fetch dice", "net"};
  if (!click) {
    surface(midX + 308, 51, 410, 364, ink, 1);
    txt(midX + 332, 73, mint, vn.dev ? "СЕТЬ    /    VIRTIO NET" : "СЕТЬ    /    INTEL PRO 1000");
    txt(midX + 332, 108, white,
        !nic                ? "Адаптер не найден"
#ifdef APERTUM_VM
        : !svcNetEnabled()  ? "Служба net остановлена"
#endif
        : !ethernetLink()     ? "Кабель отключён"
        : !net.local        ? "Получение адреса"
        : net.state > READY ? "Передача данных"
        : net.online        ? "Интернет проверен"
                            : "Локальная сеть подключена");
    int x = txt(midX + 332, 136, muted, "IPv4   ");
    for (int j = 3; j >= 0; j--) {
      x = txt(x, 136, white, num((net.local >> (8 * j)) & 255));
      if (j)
        x = txt(x, 136, white, ".");
    }
    txt(midX + 332, 167, muted, "GitHub   /   Проверка SHA-256");
  }
  for (int j = 0; j < 4; j++) {
    int y = 201 + 49 * j;
    if (!click)
      button(midX + 332, y, 360, buttons[j], j == 0);
    else if (hit(midX + 332, y, 360, 34)) {
      openapp(TERM);
      logline(commands[j]);
      networkCommand(commands[j]);
      return;
    }
  }
  if (click && !hit(midX + 308, 51, 410, 364))
    popup = 0;
}
