// ApertumOS PC edition: translate firmware events into the desktop's scan set 1.
// Only used while Boot Services are active. Insert or Ctrl+G toggles mouse mode.
// Arrows move, WASD moves precisely, Enter clicks, Space holds/releases the
// left button, Backspace right-clicks. Esc or Insert returns to normal typing.
typedef struct {
  unsigned short scan, unicode;
  U modifiers;
  B toggle, reserved[3];
} PcKeyData;
typedef struct {
  int x, y, z;
  B left, right;
} PcPointerState;
typedef struct {
  L x, y, z;
  B left, right;
} PcPointerMode;
typedef struct {
  Fn reset, read;
  void *wait;
  PcPointerMode *mode;
} PcPointer;
static Fn *pcExtendedKeys;
static PcPointer *pcMouse;
static int pcMouseKeys;
static U pcPointerGuid[] = {0x31878c87,0x11d50b75,0x90004f9a,0x4dc13f27};
static int pcUsePointerLookup;
static void pcLookupPointer(void) {
  PcPointer *current=0;
  if (services[40] && !services[40](pcPointerGuid,0,&current)) pcMouse=current;
  else pcMouse=0;
}

static void pcInputInit(void *table) {
  static U keyGuid[] = {0xdd9e7534,0x46987762,0x85f5148c,0xaa25a617};
  void *handle = *(void **)((B *)table + 40);
  pcExtendedKeys = 0;
  pcMouse = 0;
  if (handle && services[19]) {
    if (services[19](handle,keyGuid,&pcExtendedKeys)) pcExtendedKeys = 0;
    if (services[19](handle,pcPointerGuid,&pcMouse)) pcMouse = 0;
  }
  pcUsePointerLookup = !pcMouse && services[40];
  if (pcUsePointerLookup) pcLookupPointer();
}

// EFI scan codes 1..23 are navigation, F1..F12, and Escape.
static int pcScan(PcKeyData *event, U *mods) {
  static const B nav[] = {0,72,80,77,75,71,79,82,83,73,81,
                           59,60,61,62,63,64,65,66,67,68,87,88,1};
  static const B plain[] = "  1234567890-=  qwertyuiop[]  asdfghjkl;'` \\zxcvbnm,./";
  static const B upper[] = "  !@#$%^&*()_+  QWERTYUIOP{}  ASDFGHJKL:\"~ |ZXCVBNM<>?";
  U c = event->unicode, scan = event->scan;
  *mods = (event->modifiers & 0x80000000u) ? event->modifiers & 255 : 0;
  if (scan && scan < sizeof nav) return nav[scan];
  if (!c) return 0;
  if (c == 27) return 1;
  if (c == 8 || c == 127) return 14;
  if (c == 9) return 15;
  if (c == 13 || c == 10) return 28;
  if (c == ' ') return 57;
  if (c <= 26) { *mods |= 4; c += 'a'-1; }
  // Printable characters already reflect the firmware's Caps Lock and Shift.
  for (int k = 2; k <= 53; k++) {
    if (plain[k] == c) {
      if (!(*mods & 12)) *mods &= ~3u;
      return k;
    }
    if (upper[k] == c) {
      if (!(*mods & 12)) *mods |= 1;
      return k;
    }
  }
  return 0;
}

static int pcDispatch(PcKeyData *event) {
  U mods;
  int k = pcScan(event,&mods);
  if (!k) return 0;
  int toggle = k == 82 || (k == 34 && (mods & 12));
  if (toggle || (pcMouseKeys && (k == 1 || lock))) {
    if (held) mouse(0,0,0);
    pcMouseKeys = !pcMouseKeys && !lock;
    if (!lock) notify(pcMouseKeys ? "Мышь с клавиатуры / Esc для выхода" : "Обычный ввод");
    if (!lock || toggle) return 1;
  }
  if (pcMouseKeys) {
    int distance = (mods & 3) ? 48 : 16;
    int x = k == 75 ? -distance : k == 77 ? distance : k == 30 ? -1 : k == 32 ? 1 : 0;
    int y = k == 72 ? -distance : k == 80 ? distance : k == 17 ? -1 : k == 31 ? 1 : 0;
    if (x || y) mouse(x,y,held);
    else if (k == 57) mouse(0,0,(held & 1) ^ 1);
    else if (k == 28 || k == 14) {
      if (held) mouse(0,0,0);
      mouse(0,0,k == 28 ? 1 : 2);
      mouse(0,0,0);
    }
    return 1;
  }
  if (mods & 3) key(42);
  if (mods & 12) key(29);
  if (mods & 48) key(56);
  if (mods & 192) key(91);
  key(k);
  key(k + 128);
  if (mods & 192) key(219);
  if (mods & 48) key(184);
  if (mods & 12) key(157);
  if (mods & 3) key(170);
  return 1;
}

static int pcPointerDelta(int d, L resolution, int *remainder) {
  d = clamp(d,-32768,32768);
  if (!resolution || resolution > 2048) return d;
  int divisor = (int)resolution, n = d * 8 + *remainder;
  *remainder = n % divisor;
  return n / divisor;
}

static int pcInputPoll(void) {
  int changedInput = 0;
  Fn *inputProtocol = pcExtendedKeys ? pcExtendedKeys : keys;
  if (inputProtocol && inputProtocol[1]) {
    for (int n=0; n<8; n++) {
      PcKeyData event = {0};
      L status = inputProtocol[1](inputProtocol,&event);
      if (status) {
        // Some firmware only exposes the legacy console despite advertising Ex.
        if (status == 0x8000000000000003ULL) pcExtendedKeys = 0;
        break;
      }
      changedInput |= pcDispatch(&event);
    }
  }
  // A non-console USB pointer can disappear between firmware polling cycles.
  if (pcUsePointerLookup) pcLookupPointer();
  if (pcMouse && pcMouse->read) {
    static int rx, ry;
    for (int n=0; n<8; n++) {
      PcPointerState state = {0};
      if (pcMouse->read(pcMouse,&state)) break;
      if (pcMouseKeys) continue;
      PcPointerMode *mode = pcMouse->mode;
      int x = pcPointerDelta(state.x,mode ? mode->x : 0,&rx);
      int y = pcPointerDelta(state.y,mode ? mode->y : 0,&ry);
      int buttons = !!state.left | (!!state.right << 1);
      if (x || y || buttons != held) {
        mouse(x,y,buttons);
        changedInput = 1;
      }
    }
  }
  return changedInput;
}
