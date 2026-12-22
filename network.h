// Single outbound IPv4 client for the VirtualBox NAT adapter.
#include "e1000.h"
static U be16(const B *p) { return (p[0] << 8) | p[1]; }
static U be32(const B *p) { return (be16(p) << 16) | be16(p + 2); }
static void wr16(B *p, U x) {
  p[0] = x >> 8;
  p[1] = x;
}
static void wr32(B *p, U x) {
  wr16(p, x >> 16);
  wr16(p + 2, x);
}
static U netSum(const B *p, int n, U sum) {
  while (n >= 2) {
    sum += be16(p);
    p += 2;
    n -= 2;
  }
  if (n)
    sum += *p << 8;
  while (sum >> 16)
    sum = (sum & 65535) + (sum >> 16);
  return ~sum & 65535;
}
static U pseudo(U a, U b, U proto, U len) {
  return (a >> 16) + (a & 65535) + (b >> 16) + (b & 65535) + proto + len;
}
enum { OFFLINE, DISCOVER, REQUEST, READY, ARP_DNS, DNS, ARP_TCP, SYN, STREAM };
static struct {
  int state, tries, changed, kind, secure, online;
  B expectedHash[32];
  U local, router, mask, dns, server, offer, xid, peer, hop, port, sport, qid,
      ident;
  L due, renew, deadline;
  B dest[6];
  char host[128], path[384];
} net;
static char *phase[] = {"No NIC",      "DHCP discover", "DHCP request",
                        "Ready",       "ARP DNS",       "DNS",
                        "ARP gateway", "TCP SYN",       "TCP connected"};
static void netLog(char *s) {
  logline(s);
  net.changed = 1;
}
static void netIP(char *label, U ip) {
  char row[64];
  copy(row, label);
  for (int i = 3; i >= 0; i--) {
    copy(row + length(row), num((ip >> (8 * i)) & 255));
    if (i)
      copy(row + length(row), ".");
  }
  netLog(row);
}
static U randomWord(void) {
  U a, b, c, d;
  asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
  if (!(c & (1u << 30)))
    return 0;
  for (int i = 0; i < 16; i++) {
    B ok;
    asm volatile("rdrand %0; setc %1" : "=r"(a), "=qm"(ok));
    if (ok && a)
      return a;
  }
  return 0;
}
static void ethernet(B *dst, int type) {
  memset(packet, 0, sizeof packet);
  if (dst)
    memcpy(packet, dst, 6);
  else
    memset(packet, 255, 6);
  memcpy(packet + 6, mac, 6);
  wr16(packet + 12, type);
}
static B *ipHeader(U dst, int proto, int len) {
  ethernet(dst == ~0u ? 0 : net.dest, 0x800);
  B *p = packet + 14;
  p[0] = 0x45;
  wr16(p + 2, len + 20);
  wr16(p + 4, ++net.ident);
  wr16(p + 6, 0x4000);
  p[8] = 64;
  p[9] = proto;
  wr32(p + 12, net.local);
  wr32(p + 16, dst);
  wr16(p + 10, netSum(p, 20, 0));
  return p + 20;
}
static void datagram(U dst, U srcPort, U port, B *data, int n) {
  B *p = ipHeader(dst, 17, n + 8);
  wr16(p, srcPort);
  wr16(p + 2, port);
  wr16(p + 4, n + 8);
  memcpy(p + 8, data, n);
  U sum = netSum(p, n + 8, pseudo(net.local, dst, 17, n + 8));
  wr16(p + 6, sum ? sum : 65535);
  transmit(n + 42);
}
static void dhcpSend(void) {
  B msg[300] = {1, 1, 6};
  wr32(msg + 4, net.xid);
  msg[10] = 128;
  memcpy(msg + 28, mac, 6);
  wr32(msg + 236, 0x63825363);
  B *p = msg + 240;
  *p++ = 53;
  *p++ = 1;
  *p++ = net.state == DISCOVER ? 1 : 3;
  if (net.state == REQUEST) {
    *p++ = 50;
    *p++ = 4;
    wr32(p, net.offer);
    p += 4;
    *p++ = 54;
    *p++ = 4;
    wr32(p, net.server);
    p += 4;
  }
  *p++ = 55;
  *p++ = 4;
  *p++ = 1;
  *p++ = 3;
  *p++ = 6;
  *p++ = 51;
  *p = 255;
  datagram(~0u, 68, 67, msg, sizeof msg);
}
static void startDhcp(void) {
  net.online = 0;
  net.local = net.mask = net.router = net.dns = net.server = net.offer = 0;
  net.state = DISCOVER;
  net.xid = randomWord();
  if (!net.xid)
    net.xid = 0x41500000 + runtimeClock;
  net.tries = 0;
  net.due = 0;
  net.changed = 1;
}
static void dhcpReply(B *p, int n) {
  if (n < 240 || p[0] != 2 || be32(p + 4) != net.xid || !same(p + 28, mac, 6) ||
      be32(p + 236) != 0x63825363)
    return;
  U type = 0, server = 0, mask = 0, router = 0, dns = 0, lease = 3600;
  for (int i = 240; i < n;) {
    int tag = p[i++];
    if (!tag)
      continue;
    if (tag == 255)
      break;
    if (i == n)
      return;
    int l = p[i++];
    if (i + l > n)
      return;
    if (tag == 53 && l == 1)
      type = p[i];
    if (l >= 4) {
      U v = be32(p + i);
      if (tag == 1)
        mask = v;
      if (tag == 3)
        router = v;
      if (tag == 6)
        dns = v;
      if (tag == 54)
        server = v;
      if (tag == 51)
        lease = v;
    }
    i += l;
  }
  if (type == 2 && net.state == DISCOVER && server && be32(p + 16)) {
    net.offer = be32(p + 16);
    net.server = server;
    net.state = REQUEST;
    net.tries = 0;
    net.due = 0;
  } else if (type == 5 && net.state == REQUEST && server == net.server &&
             be32(p + 16) == net.offer && mask) {
    // A LAN-only lease can validly omit DHCP router and DNS options.
    net.local = net.offer;
    net.mask = mask;
    net.router = router;
    net.dns = dns;
    net.state = READY;
    net.renew = runtimeClock + (L)lease * 50;
    net.changed = 1;
    notify(router && dns ? "Сеть подключена" : "Локальная сеть подключена");
  }
}
static void arp(U op, B *target, U addr) {
  ethernet(target, 0x806);
  B *p = packet + 14;
  wr16(p, 1);
  wr16(p + 2, 0x800);
  p[4] = 6;
  p[5] = 4;
  wr16(p + 6, op);
  memcpy(p + 8, mac, 6);
  wr32(p + 14, net.local);
  if (target)
    memcpy(p + 18, target, 6);
  wr32(p + 24, addr);
  transmit(60);
}
static void netEnd(char *message);
static void route(U ip, int state) {
  if (!net.router && ((ip ^ net.local) & net.mask)) {
    netEnd("No default route");
    return;
  }
  net.hop = ((ip ^ net.local) & net.mask) ? net.router : ip;
  net.state = state;
  net.tries = 0;
  net.due = 0;
}
static void dnsSend(void) {
  B q[180] = {0};
  wr16(q, net.qid);
  q[2] = 1;
  q[5] = 1;
  int i = 12;
  char *s = net.host;
  while (*s) {
    int start = i++;
    while (*s && *s != '.')
      q[i++] = *s++;
    q[start] = i - start - 1;
    if (*s)
      s++;
  }
  i++;
  wr16(q + i, 1);
  wr16(q + i + 2, 1);
  datagram(net.dns, net.sport, 53, q, i + 4);
}
static int skipName(B *p, int n, int i) {
  while (i < n) {
    int l = p[i++];
    if (!l)
      return i;
    if ((l & 192) == 192)
      return i < n ? i + 1 : -1;
    if (l > 63)
      return -1;
    i += l;
  }
  return -1;
}
static void dnsReply(B *p, int n) {
  if (n < 12 || be16(p) != net.qid || !(p[2] & 128) || be16(p + 4) != 1)
    return;
  int i = skipName(p, n, 12);
  if (i < 0 || i + 4 > n)
    return;
  i += 4;
  for (U a = 0; a < be16(p + 6); a++) {
    i = skipName(p, n, i);
    if (i < 0 || i + 10 > n)
      return;
    int l = be16(p + i + 8);
    if (i + 10 + l > n)
      return;
    if (be16(p + i) == 1 && be16(p + i + 2) == 1 && l == 4) {
      net.peer = be32(p + i + 10);
      netIP("DNS A: ", net.peer);
      route(net.peer, ARP_TCP);
      return;
    }
    i += 10 + l;
  }
  netEnd("DNS: no IPv4 answer");
}
#include "transport.h"
static void receiveFrame(B *f, int len) {
  B *p = f + 14;
  if (be16(f + 12) == 0x806 && len >= 42 && net.local &&
      be32(p) == 0x00010800 && be16(p + 4) == 0x604 &&
      be32(p + 24) == net.local) {
    if (be16(p + 6) == 1)
      arp(2, p + 8, be32(p + 14));
    else if (be16(p + 6) == 2 && be32(p + 14) == net.hop &&
             (net.state == ARP_DNS || net.state == ARP_TCP)) {
      memcpy(net.dest, p + 8, 6);
      net.state = net.state == ARP_DNS ? DNS : SYN;
      net.due = net.tries = 0;
    }
    return;
  }
  if (be16(f + 12) != 0x800 || len < 34 || p[0] != 0x45 || netSum(p, 20, 0) ||
      (be16(p + 6) & 0x3fff))
    return;
  int n = be16(p + 2) - 20;
  if (n < 8 || 34 + n > len)
    return;
  U src = be32(p + 12), dst = be32(p + 16), proto = p[9];
  p += 20;
  if (net.local && dst != net.local)
    return;
  if (proto == 17 && be16(p + 4) == n) {
    if (be16(p + 6) && netSum(p, n, pseudo(src, dst, 17, n)))
      return;
    if (be16(p) == 67 && be16(p + 2) == 68 && net.state <= REQUEST)
      dhcpReply(p + 8, n - 8);
    if (net.state == DNS && src == net.dns && be16(p) == 53 &&
        be16(p + 2) == net.sport)
      dnsReply(p + 8, n - 8);
  } else if (proto == 6 && net.state >= SYN && src == net.peer && n >= 20 &&
             be16(p) == net.port && be16(p + 2) == net.sport &&
             !netSum(p, n, pseudo(src, dst, 6, n)))
    tcpReceive(p, n);
}
static int netPoll(void) {
  if (!nic)
    return 0;
  if (!(REG(8) & 2)) {
    if (net.local)
      startDhcp();
    return 0;
  }
  pollEthernet();
  if (net.state == READY && runtimeClock >= net.renew)
    startDhcp();
  if (net.state > READY && runtimeClock >= net.deadline)
    netEnd("Network timeout");
  if (net.state == STREAM)
    tcpPump();
  else if (net.state != READY && runtimeClock >= net.due) {
    if (++net.tries > 5) {
      if (net.local) {
        netLog(phase[net.state]);
        netEnd("No reply");
      } else {
        startDhcp();
        net.due = runtimeClock + 300;
      }
    } else {
      net.due = runtimeClock + 150;
      if (net.state <= REQUEST)
        dhcpSend();
      else if (net.state == ARP_DNS || net.state == ARP_TCP)
        arp(1, 0, net.hop);
      else if (net.state == DNS)
        dnsSend();
      else if (net.state == SYN)
        tcpSend(2, 0, 0);
    }
  }
  int r = net.changed;
  net.changed = 0;
  return r;
}
