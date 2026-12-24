// One TCP stream. Bounded input window and one outstanding transmit segment.
#include <bearssl.h>
#include "trust.h"
#include "catalog.h"
static const br_x509_trust_anchor root = {
    {rootDN, sizeof rootDN},
    BR_X509_TA_CA,
    {BR_KEYTYPE_RSA,
     {.rsa = {rootMod, sizeof rootMod, rootExp, sizeof rootExp}}}};
static br_ssl_client_context tls;
static br_x509_minimal_context chain;
static B tlsBuffer[BR_SSL_BUFSIZE_BIDI];
static struct {
  U seq, ack, pending, rxlen, used, header, expected, requestLen;
  B out[1200], rx[32768], body[48 * 1024 + 1];
  char request[768];
  int requestSent, retries, chunked, closed;
#ifdef APERTUM_VM
  int html;
#endif
  L retry;
} tcp;
static void tcpSend(int flags, B *data, int n) {
  int h = flags == 2 ? 24 : 20;
  B *p = ipHeader(net.peer, 6, h + n);
  wr16(p, net.sport);
  wr16(p + 2, net.port);
  wr32(p + 4, tcp.seq);
  wr32(p + 8, tcp.ack);
  p[12] = h << 2;
  p[13] = flags;
  wr16(p + 14, 16384);
  if (h == 24)
    wr32(p + 20, 0x020404b0);
  if (n)
    memcpy(p + h, data, n);
  wr16(p + 16, netSum(p, h + n, pseudo(net.local, net.peer, 6, h + n)));
  transmit(34 + h + n);
}
static void netEnd(char *message) {
  if (net.state == STREAM && ethernetLink())
    tcpSend(0x11, 0, 0);
  net.state = READY;
#ifdef APERTUM_VM
  if (net.kind == NET_PAGE)
    browserStatus(message);
#endif
  netLog(message);
}
static void tcpReceive(B *p, int n) {
  int head = (p[12] >> 4) * 4;
  U seq = be32(p + 4), ack = be32(p + 8), flags = p[13];
  if (head < 20 || head > n || !(flags & 16))
    return;
  if (flags & 4) {
    netEnd("TCP reset");
    return;
  }
  if (net.state == SYN) {
    if (!(flags & 2) || ack != tcp.seq + 1)
      return;
    tcp.seq = ack;
    tcp.ack = seq + 1;
    net.state = STREAM;
    tcpSend(16, 0, 0);
    return;
  }
  if (tcp.pending && ack == tcp.seq + tcp.pending) {
    tcp.seq = ack;
    tcp.pending = 0;
  }
  n -= head;
  if (!n && !(flags & 3))
    return;
  if (seq == tcp.ack && n <= 16384 && tcp.rxlen + n <= sizeof tcp.rx) {
    memcpy(tcp.rx + tcp.rxlen, p + head, n);
    tcp.rxlen += n;
    tcp.ack += n;
    if (flags & 1) {
      tcp.ack++;
      tcp.closed = 1;
    }
  }
  tcpSend(16, 0, 0);
}
static int tlsStart(void) {
  U entropy[12];
  for (int i = 0; i < 12; i++)
    if (!(entropy[i] = randomWord()))
      return 0;
  br_ssl_client_init_full(&tls, &chain, &root, 1);
  br_ssl_engine_set_versions(&tls.eng, BR_TLS12, BR_TLS12);
  static const uint16_t suites[] = {
      BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
      BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
      BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
      BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256};
  br_ssl_engine_set_suites(&tls.eng, suites, 4);
  br_ssl_engine_set_buffer(&tls.eng, tlsBuffer, sizeof tlsBuffer, 1);
  br_ssl_engine_inject_entropy(&tls.eng, entropy, sizeof entropy);
  // The VM RTC uses local Moscow time (UTC+3).
  int year = 2000 + rtc(9), month = rtc(8), day = rtc(7);
  if (month < 1 || month > 12 || day < 1 || day > 31)
    return 0;
  int days = 719528;
  for (int y = 1970; y < year; y++)
    days += 365 + (!(y % 4));
  int md[] = {31, 28 + !(year % 4), 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  for (int m = 1; m < month; m++)
    days += md[m - 1];
  days += day - 1;
  int seconds = (rtc(4) - 3) * 3600 + rtc(2) * 60 + rtc(0);
  if (seconds < 0) {
    days--;
    seconds += 86400;
  }
  br_x509_minimal_set_time(&chain, days, seconds);
  return br_ssl_client_reset(&tls, net.host, 0);
}
static void saveDownload(B *body, U n) {
  int k = net.kind - 1;
  static _Alignas(8) B aligned[32768];
  if (n > sizeof aligned || n < 264) {
    netEnd("Invalid package size");
    return;
  }
  memcpy(aligned, body, n);
  Package *p = (Package *)aligned;
  B digest[32];
  br_sha256_context sha;
  br_sha256_init(&sha);
  br_sha256_update(&sha, body, n);
  br_sha256_out(&sha, digest);
  if (!same(digest, net.expectedHash, 32) || !verified(p, n) ||
      (k < 2 && (n != catalog[k].len || !eq(p->id, catalog[k].id)))) {
    netEnd("Rejected: SHA-256 or package format mismatch");
    return;
  }
  netLog("TLS 1.2 / SHA-256 / A1: OK");
  char name[40];
  copy(name, p->id);
  copy(name + length(name), ".ospkg");
  int i = idByName(INBOX, name);
  if (i >= 0) {
    if (nodes[i].type == PKG && nodes[i].size == n && same(files[i], body, n))
      netEnd("Downloaded. Identical copy already in /inbox");
    else
      netEnd("Name in use. Existing file preserved.");
    return;
  }
  if (!mounted || !syncVolume() || (i = create(INBOX, name, PKG)) < 0) {
    netEnd("Inbox unavailable or full");
    return;
  }
  memcpy(files[i], body, n);
  nodes[i].size = n;
  if (!syncVolume()) {
    erase(i);
    netEnd("Write failed");
    return;
  }
  listDir();
  notify("Пакет загружен в inbox");
  netLog(name);
  netEnd("Saved to /inbox. Use pkg install ID");
}
static int starts(B *p, char *s) {
  while (*s) {
    int c = *p++;
    if (c >= 'A' && c <= 'Z')
      c += 32;
    if (c != *s++)
      return 0;
  }
  return 1;
}
#ifdef APERTUM_VM
static int httpValue(B *p, char *value) {
  while (*p == ' ' || *p == '\t')
    p++;
  if (!starts(p, value))
    return 0;
  p += length(value);
  while (*p == ' ' || *p == '\t')
    p++;
  return *p == '\r' || *p == ';';
}
#endif
static void httpData(B *data, U size, int final) {
  if (size > sizeof tcp.body - 1 - tcp.used) {
    netEnd("Response too large (48 KiB)");
    return;
  }
  if (size)
    memcpy(tcp.body + tcp.used, data, size);
  tcp.used += size;
  B *b = tcp.body;
  b[tcp.used] = 0;
  if (!tcp.header) {
    for (U j = 3; j < tcp.used; j++)
      if (same(b + j - 3, "\r\n\r\n", 4)) {
        tcp.header = j + 1;
        break;
      }
    if (!tcp.header) {
      if (final || tcp.used > 12288)
        netEnd("Invalid HTTP header");
      return;
    }
    if (tcp.header < 16 || !starts(b, "http/1.")) {
      netEnd("Invalid HTTP response");
      return;
    }
    char status[32] = "HTTP ";
    memcpy(status + 5, b + 9, 3);
    netLog(status);
    if (!same(b + 9, "200", 3)) {
      netEnd("HTTP request refused or redirected");
      return;
    }
    for (U j = 1; j < tcp.header; j++)
      if (b[j - 1] == '\n') {
        if (starts(b + j, "content-length:")) {
          U t = j + 15;
          while (b[t] == ' ')
            t++;
          U l = 0;
          while (b[t] >= '0' && b[t] <= '9') {
            l = l * 10 + b[t++] - '0';
            if (l > 49152) {
              netEnd("Response too large");
              return;
            }
          }
          tcp.expected = l;
        }
        if (starts(b + j, "transfer-encoding: chunked"))
          tcp.chunked = 1;
#ifdef APERTUM_VM
        if (net.kind == NET_PAGE && starts(b + j, "content-type:")) {
          B *value = b + j + 13;
          tcp.html = httpValue(value, "text/html");
          if (!tcp.html && !httpValue(value, "text/plain")) {
            netEnd("Only HTML and plain text are supported");
            return;
          }
        }
        if (net.kind == NET_PAGE && starts(b + j, "content-encoding:") &&
            !httpValue(b + j + 17, "identity")) {
          netEnd("Compressed pages are unsupported");
          return;
        }
#endif
      }
  }
  B *body = b + tcp.header;
  U n = tcp.used - tcp.header;
  if (tcp.chunked) {
    U pos = 0, total = 0;
    while (1) {
      U len = 0, base = pos;
      while (pos < n && body[pos] != '\r') {
        int c = body[pos++];
        int v = c >= '0' && c <= '9'                 ? c - '0'
                : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10
                                                     : -1;
        if (v < 0 || len > 49152) {
          netEnd("Bad HTTP chunk");
          return;
        }
        len = len * 16 + v;
      }
      if (pos + 4 + len > n) {
        if (final)
          netEnd("Truncated chunks");
        return;
      }
      if (pos == base || body[pos + 1] != '\n' ||
          !same(body + pos + 2 + len, "\r\n", 2)) {
        netEnd("Bad chunk boundary");
        return;
      }
      if (!len)
        break;
      pos += len + 4;
      total += len;
    }
    pos = 0;
    for (U done = 0; done < total;) {
      U len = 0;
      while (body[pos] != '\r') {
        int c = body[pos++];
        len = len * 16 + (c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
      }
      pos += 2;
      for (U i = 0; i < len; i++)
        body[done++] = body[pos++];
      pos += 2;
    }
    n = total;
  } else if (tcp.expected) {
    if (n < tcp.expected) {
      if (final)
        netEnd("Truncated response");
      return;
    }
    n = tcp.expected;
  } else if (!final)
    return;
  char result[48];
  copy(result, num(n));
  copy(result + length(result), " bytes received");
  netLog(result);
  if ((net.kind && net.kind <= 2) || eq(net.host, "example.com"))
    net.online = 1;
#ifdef APERTUM_VM
  if (net.kind == NET_PAGE) {
    netEnd(browserReceive(body, n, tcp.html) ? "Page loaded" : "No readable text");
    return;
  }
#endif
  if (net.kind) {
    saveDownload(body, n);
    return;
  }
  for (U i = 0; i < min(n, 240); i++)
    if (body[i] < 32 || body[i] > 126)
      body[i] = ' ';
  body[min(n, 240)] = 0;
  netLog((char *)body);
  netEnd("GET complete");
}
static void consume(U n) {
  tcp.rxlen -= n;
  for (U i = 0; i < tcp.rxlen; i++)
    tcp.rx[i] = tcp.rx[i + n];
}
static void sendPart(B *p, U n) {
  memcpy(tcp.out, p, n);
  tcp.pending = n;
  tcp.retry = runtimeClock + 150;
  tcp.retries = 0;
  tcpSend(24, tcp.out, n);
}
static void tcpPump(void) {
  if (tcp.pending && runtimeClock >= tcp.retry) {
    if (++tcp.retries > 4) {
      netEnd("TCP send timeout");
      return;
    }
    tcp.retry = runtimeClock + 200;
    tcpSend(24, tcp.out, tcp.pending);
  }
  if (!net.secure) {
    if (!tcp.requestSent) {
      sendPart((B *)tcp.request, tcp.requestLen);
      tcp.requestSent = 1;
    }
    if (tcp.rxlen || tcp.closed) {
      httpData(tcp.rx, tcp.rxlen, tcp.closed);
      tcp.rxlen = 0;
    }
    return;
  }
  for (int i = 0; i < 64 && net.state == STREAM; i++) {
    size_t len;
    B *p;
    U state = br_ssl_engine_current_state(&tls.eng);
    if (state & BR_SSL_CLOSED) {
      int err = br_ssl_engine_last_error(&tls.eng);
      if (err) {
        netLog("TLS error");
        netEnd(num(err));
      } else
        httpData(0, 0, 1);
      return;
    }
    if ((state & BR_SSL_SENDREC) && !tcp.pending) {
      p = br_ssl_engine_sendrec_buf(&tls.eng, &len);
      len = min(len, sizeof tcp.out);
      sendPart(p, len);
      br_ssl_engine_sendrec_ack(&tls.eng, len);
    } else if (state & BR_SSL_RECVAPP) {
      p = br_ssl_engine_recvapp_buf(&tls.eng, &len);
      httpData(p, len, 0);
      br_ssl_engine_recvapp_ack(&tls.eng, len);
    } else if ((state & BR_SSL_SENDAPP) && !tcp.requestSent) {
      p = br_ssl_engine_sendapp_buf(&tls.eng, &len);
      if (len < tcp.requestLen) {
        netEnd("TLS request too long");
        return;
      }
      memcpy(p, tcp.request, tcp.requestLen);
      br_ssl_engine_sendapp_ack(&tls.eng, tcp.requestLen);
      br_ssl_engine_flush(&tls.eng, 0);
      tcp.requestSent = 1;
    } else if ((state & BR_SSL_RECVREC) && tcp.rxlen) {
      p = br_ssl_engine_recvrec_buf(&tls.eng, &len);
      len = min(len, tcp.rxlen);
      memcpy(p, tcp.rx, len);
      consume(len);
      br_ssl_engine_recvrec_ack(&tls.eng, len);
    } else {
      if (tcp.closed && !tcp.rxlen)
        netEnd("TLS stream interrupted");
      break;
    }
  }
}
