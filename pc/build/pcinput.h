// ApertumOS PC edition: translate firmware events into the desktop's scan set 1.
// Only used while Boot Services are active. Insert or Ctrl+G toggles mouse mode.
// Arrows move, WASD moves precisely, Enter clicks, Space holds/releases the
// left button, Backspace right-clicks. Esc or Insert returns to normal typing.
typedef struct {
  unsigned short scan, unicode;
  U modifiers;
  B toggle, reserved[3];
} PcKeyData;
#include "efi_pointer.h"
static Fn *pcExtendedKeys;
static void *pcInputHandle;
static EfiSource pcSources[2];
enum { HID_MAX = 8, PC_ACTION = 1, PC_MOTION = 2 };
static int pcMouseKeys;
static B pcHidButtons[HID_MAX];

// Only button transitions and drags require the full desktop input path.
// Firmware and raw HID devices keep independent button ownership.
static int pcEmit(PointerSample s) {
  int buttons = pcSources[0].buttons | pcSources[1].buttons;
  for (int i = 0; i < HID_MAX; ++i) buttons |= pcHidButtons[i];
  int moved = s.absolute ? (s.x != mx || s.y != my) : (s.x || s.y);
  int result = 0;
  if (moved || buttons != held) {
    result = (buttons || held) ? PC_ACTION : PC_MOTION;
    if (s.absolute) pointerAt(s.x, s.y, buttons);
    else mouse(s.x, s.y, buttons);
  }
  if (pointerScroll(s.wheel)) result |= PC_ACTION;
  return result;
}

static void pcInputInit(void *table) {
  static U keyGuid[] = {0xdd9e7534,0x46987762,0x85f5148c,0xaa25a617};
  pcInputHandle = *(void **)((B *)table + 40);
  pcExtendedKeys = 0;
  if (pcInputHandle && services[19] &&
      services[19](pcInputHandle,keyGuid,&pcExtendedKeys))
    pcExtendedKeys = 0;
  memset(pcSources, 0, sizeof pcSources);
  memset(pcHidButtons, 0, sizeof pcHidButtons);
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

// Some extended consoles expose modifier-only reports. Raw USB keyboards
// always do. Keep the two sources separate and synthesize only complete taps.
typedef struct { B win, pair; } PcChord;
static int pcChord(PcChord *state, U mods, int hasKey) {
  int action=0;
  if (mods&192) {
    if (!state->win) state->win=1;
    if (hasKey || (mods&63) || pcMouseKeys || lock) state->win=2;
  } else {
    if (state->win==1 && !pcMouseKeys && !lock) {
      key(91);
      key(219);
      action=1;
    }
    state->win=0;
  }
  int pair=(mods&3) && (mods&48) && !(mods&204);
  if (pair && !state->pair && !pcMouseKeys && !lock) {
    key(42);
    key(56);
    key(184);
    key(170);
    action=1;
  }
  state->pair=pair;
  return action;
}

static int pcDispatch(PcKeyData *event) {
  U mods;
  int k = pcScan(event,&mods);
  if (!k) return 0;
  int toggle = k == 82 || (k == 34 && (mods & 12));
  if (toggle || (pcMouseKeys && (k == 1 || lock))) {
    if (held) mouse(0,0,0);
    memset(pcHidButtons, 0, sizeof pcHidButtons);
    pcSources[0].buttons = pcSources[1].buttons = 0;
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
  // Alt+Shift was already delivered on the modifier transition.
  if ((mods&3) && !(mods&204)) mods&=~48u;
  // Firmware applies Caps Lock to Latin letters only. Some punctuation
  // positions also represent letters in the Russian layout.
  if (ru && !lock && (event->toggle&0x84)==0x84 &&
      (k==26 || k==27 || k==39 || k==40 || k==41 || k==51 || k==52))
    mods=(mods&~3u)|!(mods&3);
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
      static PcChord chord;
      if (event.modifiers&0x80000000u)
        changedInput |= pcChord(&chord,event.modifiers,event.scan || event.unicode);
      changedInput |= pcDispatch(&event);
    }
  }
  for (int type = 0; type < 2; type++) {
    EfiSource *src = &pcSources[type];
    for (int n = 0; n < 8; n++) {
      PcPointer *p = efiFindPointer(services, pcInputHandle, type);
      PointerSample s;
      if (!efiReadPointer(src, p, type, W, H, &s)) break;
      if (pcMouseKeys) {
        src->buttons = 0;
        continue;
      }
      changedInput |= pcEmit(s);
    }
  }
  return changedInput;
}
