// Set 1 make/break events. The right PS/2 Ctrl and Alt use distinct logical
// codes. USB folds left/right into one event while either key remains down.
static struct {
  int ctrl, alt, shift, super, winTap, layoutTap, caps, capsDown, deleteDown;
} keyboard;

static int keyboardShortcuts(void) {
#ifdef APERTUM_INSTALLER
  if (ssdStage) return 0;
#endif
  return !lock && !dialog;
}

// Return true only for make codes which still need application dispatch.
static int keyPress(int code) {
  int k=code&127, down=!(code&128);
  if (down && k!=42 && k!=54 && k!=56 && k!=100) keyboard.layoutTap=0;
  if (k==83) {
    // A held PS/2 key can resend make codes even after focus has switched.
    if (down && keyboard.deleteDown) return 0;
    keyboard.deleteDown=down;
  }
  if (down || k==83 || k==29 || k==97) deleting=0;
  if (k==91 || k==92) {
    int bit=k==91 ? 1 : 2;
    if (down) {
      if (!keyboard.super)
        keyboard.winTap=keyboardShortcuts() && !keyboard.alt && !keyboard.ctrl &&
                        !keyboard.shift && !keyboard.deleteDown;
      keyboard.super|=bit;
    } else {
      keyboard.super&=~bit;
      if (!keyboard.super && keyboard.winTap) {
        keyboard.winTap=0;
        if (keyboardShortcuts()) toggleMenu();
      }
    }
    return 0;
  }
  if (down) keyboard.winTap=0;
  if (k==58) {
    if (down && !keyboard.capsDown) keyboard.caps^=1;
    keyboard.capsDown=down;
    return 0;
  }
  int *state=k==29 || k==97 ? &keyboard.ctrl :
             k==42 || k==54 ? &keyboard.shift :
             k==56 || k==100 ? &keyboard.alt : 0;
  if (!state) return down;
  int both=keyboard.alt && keyboard.shift;
  int bit=k==97 || k==54 || k==100 ? 2 : 1;
  if (down) *state|=bit;
  else *state&=~bit;
  // Delay layout switching until the chord is released. Alt+Shift+Tab
  // is a reverse task switch and must leave the typing language alone.
  if (!both && keyboard.alt && keyboard.shift)
    keyboard.layoutTap=!keyboard.ctrl && !keyboard.super && keyboardShortcuts();
  if (both && !(keyboard.alt && keyboard.shift)) {
    if (keyboard.layoutTap && keyboardShortcuts()) ru^=1;
    keyboard.layoutTap=0;
  }
  return 0;
}

// edit() translates these key positions to Cyrillic using the active layout.
// Brackets, semicolon, quote, grave, comma and period are letters in Russian.
static char keyCharacter(int k, int russian) {
  static const char plain[]="__1234567890-=__qwertyuiop[]__asdfghjkl;'`_\\zxcvbnm,./";
  static const char upper[]="__!@#$%^&*()_+__QWERTYUIOP{}__ASDFGHJKL:\"~_|ZXCVBNM<>?";
  if (k==57) return ' ';
  if (k<2 || k>53 || plain[k]=='_') return 0;
  int letter=(plain[k]>='a' && plain[k]<='z') ||
             (russian && (k==26 || k==27 || k==39 || k==40 || k==41 || k==51 || k==52));
  return (!!keyboard.shift ^ (keyboard.caps && letter)) ? upper[k] : plain[k];
}
