// Scripted i8042 responses and streaming packets. No port I/O on the host.
#include <assert.h>
#include <stdio.h>
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;

static int aux, reply = -1, pendingId = -1, deviceId, retry, missing, enables, rate;
static B rates[3];
static int rateCount;

static void out(U port, B value) {
  assert(reply < 0);
  if (port == 0x64) {
    if (value == 0xd4) aux = 1;
    else if (value == 0x20) reply = 0x37;
    else if (value == 0x60) aux = -1;
    else if (value == 0xae) aux = 0;
    else assert(value == 0xad || value == 0xa8 || value == 0xa7);
    return;
  }
  assert(port == 0x60);
  if (aux == -1) {
    assert(value == 0x74);
    aux = 0;
    return;
  }
  if (!aux) {
    assert(value == 0xf4);
    enables++;
  } else {
    if (missing) return;
    if (retry) {
      --retry;
      reply = 0xfe;
      return;
    }
    if (rate) {
      assert(rateCount < 3);
      rates[rateCount++] = value;
      rate = 0;
    } else if (value == 0xf3) rate = 1;
    else if (value == 0xf2) pendingId = deviceId;
    else assert(value == 0xf5 || value == 0xf6 || value == 0xf4);
  }
  reply = 0xfa;
}
static B in(U port) {
  if (port == 0x64) return reply < 0 ? 0 : (aux ? 33 : 1);
  assert(port == 0x60 && reply >= 0);
  B byte = reply;
  reply = pendingId;
  pendingId = -1;
  if (reply < 0) aux = 0;
  return byte;
}

#include "ps2.h"

static int x, y, buttons, wheel;
static int feed(B byte) {
  return psDecode(&psMouse, 33, byte, 0, &x, &y, &buttons, &wheel);
}

int main(void) {
  assert(!psScanCode(0xe0) && !psScanCode(42));
  assert(!psScanCode(0xe0) && psScanCode(29)==97);
  assert(!psScanCode(0xe0) && psScanCode(83)==83);
  assert(!psScanCode(0xe0) && psScanCode(211)==211);
  assert(!psScanCode(0xe0) && psScanCode(157)==225);
  assert(!psScanCode(0xe0) && psScanCode(56)==100);
  assert(!psScanCode(0xe0) && psScanCode(184)==228);
  assert(!psScanCode(0xe0) && psScanCode(91)==91);
  assert(!psScanCode(0xe0) && psScanCode(219)==219);
  const B pause[]={0xe1,0x1d,0x45,0xe1,0x9d,0xc5};
  for (int i=0;i<6;i++) assert(!psScanCode(pause[i]));
  assert(psScanCode(42)==42 && psScanCode(170)==170);
  retry = 1;
  ps2();
  assert(enables == 1 && psMouseReady && !psMouse.id && !retry);
  assert(rateCount == 3 && rates[0] == 200 && rates[1] == 100 && rates[2] == 80);
  assert(!feed(0) && !feed(0x39) && !feed(255) && feed(254));
  assert(x == -1 && y == 2 && buttons == 1 && !wheel);
  assert(!feed(0xc8) && !feed(10) && feed(20));
  assert(!x && !y && !buttons);
  assert(!feed(8) && !psDecode(&psMouse, 0xa1, 0, 0, &x, &y, &buttons, &wheel));
  assert(!psMouse.used);
  assert(!feed(8) && !psDecode(&psMouse, 33, 1, 6, &x, &y, &buttons, &wheel));
  assert(!psMouse.used);
  for (int id = 3; id <= 4; id++) {
    deviceId = id;
    rateCount = 0;
    ps2();
    assert(psMouseReady && psMouse.id == id);
    assert(!feed(10) && !feed(255) && !feed(1) && feed(id == 3 ? 255 : 31));
    assert(wheel == -1 && x == 255 && y == -1 && buttons == 2);
    assert(!feed(8) && !feed(0) && !feed(0) && feed(1));
    assert(!buttons && wheel == 1);
  }
  retry = 3;
  ps2();
  assert(!psMouseReady && !retry && enables == 4);
  missing = 1;
  ps2();
  assert(!psMouseReady && enables == 5);
  puts("PASS extended keyboard scan codes, i8042 negotiation, RESEND, missing mouse, PS/2 IDs 0/3/4, framing and overflow");
}
