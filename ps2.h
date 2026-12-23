// i8042 after ExitBootServices. No firmware callbacks, no IRQ1/12 handlers.
// Keep the keyboard inhibited while negotiating the AUX packet format.
typedef struct {
  B packet[4], used, id;
  L lastTick;
} Ps2Mouse;

static Ps2Mouse psMouse;
static int psMouseReady;

static int psWrite(U port, B value) {
  for (int i = 0; i < 100000; ++i)
    if (!(in(0x64) & 2)) {
      out(port, value);
      return 1;
    }
  return 0;
}

static int psRead(int aux) {
  for (int i = 0; i < 100000; ++i) {
    B status = in(0x64);
    if (!(status & 1))
      continue;
    B value = in(0x60);
    if (!(status & 0xc0) && !!(status & 32) == aux)
      return value;
  }
  return -1;
}

static int psCommand(int aux, B command) {
  for (int tries = 0; tries < 3; ++tries) {
    if ((aux && !psWrite(0x64, 0xd4)) || !psWrite(0x60, command))
      return 0;
    int reply = psRead(aux);
    if (reply != 0xfe) // RESEND
      return reply == 0xfa;
  }
  return 0;
}

static int psRate(B rate) {
  return psCommand(1, 0xf3) && psCommand(1, rate);
}

static int psEnableMouse(void) {
  if (!psWrite(0x64, 0xa8) || !psCommand(1, 0xf5))
    return 0;
  // IntelliMouse negotiation. Standard mice keep ID 0 (three bytes).
  int id = -1;
  if (psCommand(1, 0xf6) && psRate(200) && psRate(100) && psRate(80) &&
      psCommand(1, 0xf2))
    id = psRead(1);
  if (id != 0 && id != 3 && id != 4) {
    if (!psCommand(1, 0xf6))
      return 0;
    id = 0;
  }
  psMouse = (Ps2Mouse){.id = id};
  return psCommand(1, 0xf4);
}

static void ps2(void) {
  if (!psWrite(0x64, 0xad) || !psWrite(0x64, 0xa7))
    return;
  for (int i = 0; i < 128 && (in(0x64) & 1); ++i)
    in(0x60);
  int cfg = psWrite(0x64, 0x20) ? psRead(0) : -1;
  if (cfg >= 0 && psWrite(0x64, 0x60) && psWrite(0x60, (cfg & 12) | 0x70))
    psMouseReady = psEnableMouse();
  if (psWrite(0x64, 0xae))
    psCommand(0, 0xf4);
}

// The i8042 translates the keyboard into scan set 1. Extended navigation
// keys may be wrapped in synthetic Shift events. They must not change case
// or trigger Alt+Shift. Keep right Ctrl and Alt independent of the left pair.
static int psScanCode(B code) {
  static int extended, pause;
  if (pause) { pause--; return 0; }
  if (code==0xe1) { extended=0; pause=5; return 0; }
  if (code==0xe0) { extended=1; return 0; }
  if (!extended) return code;
  extended=0;
  switch (code&127) {
    case 42: case 54: case 55: return 0; // synthetic Shift and Print Screen
    case 29: return 97 | (code&128);
    case 56: return 100 | (code&128);
    default: return code;
  }
}

// Wheel units are rows, positive towards the bottom of the document.
static int psDecode(Ps2Mouse *m, B status, B byte, L tick,
                    int *x, int *y, int *buttons, int *wheel) {
  if (status & 0xc0) { // parity or controller timeout
    m->used = 0;
    return 0;
  }
  if (tick - m->lastTick > 5)
    m->used = 0;
  m->lastTick = tick;
  if (!m->used && !(byte & 8))
    return 0;
  B *p = m->packet;
  p[m->used++] = byte;
  if (m->used < (m->id ? 4 : 3))
    return 0;
  m->used = 0;
  // Overflow invalidates that axis only. Never lose a button release.
  *x = p[0] & 64 ? 0 : p[1] - ((p[0] & 16) ? 256 : 0);
  *y = p[0] & 128 ? 0 : ((p[0] & 32) ? 256 : 0) - p[2];
  *buttons = p[0] & 3;
  *wheel = m->id == 4 ? (int)(p[3] & 7) - (p[3] & 8)
                      : m->id == 3 ? (signed char)p[3] : 0;
  return 1;
}
