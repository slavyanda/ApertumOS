static const BootChoice vmBootChoices[] = {
#ifdef APERTUM_LIVE
  {'1', BOOT_USB, "Live desktop", "Try Horizon without saving changes"},
#else
  {'1', BOOT_DRIVE, "Horizon", "Start ApertumOS with automatic video settings"},
#endif
  {'2', BOOT_DISPLAY, "1024 x 768", "Start Horizon at 1024 x 768 if available"},
  {'3', BOOT_DISPLAY, "1280 x 720", "Start Horizon at 1280 x 720 if available"},
  {'4', BOOT_SHIELD, "Safe graphics", "Use the firmware framebuffer only"},
  {'5', BOOT_DIAG, "Diagnostics", "Show the current UEFI video mode"},
#ifdef APERTUM_SETUP
  {'I', BOOT_INSTALL, "Install", "Install Horizon to an eligible blank IDE drive"},
#endif
};
enum { VM_BOOT_COUNT = sizeof vmBootChoices / sizeof *vmBootChoices };

static void vmBootMode(int selected) {
  safeBoot = selected == 3;
  requestedWidth = selected == 1 || safeBoot ? 1024 : selected == 2 ? 1280 : 0;
}

#ifndef APERTUM_SETUP
// Use the firmware input event and a one-second timer before ExitBootServices.
typedef struct {
  Fn reset, read;
  void *wait;
} BootInput;

static void vmBootMenu(void *table, Fn *bs) {
  BootInput *input = *(BootInput **)((B *)table + 48);
  void *timer = 0;
  if (!input || !input->read || !input->wait ||
      bs[10]((void *)0x80000000u, (L)0, (void *)0, (void *)0, &timer))
    return;
  if (bs[11](timer, 1, (L)10000000)) {
    bs[14](timer);
    return;
  }

  void *events[] = {input->wait, timer};
  int selected = 0, seconds = 3, full = 1;
  const char *status = 0;
  char mode[32] = "UEFI GOP  /  ";
  copy(mode + length(mode), num(W));
  copy(mode + length(mode), " x ");
  copy(mode + length(mode), num(H));
  for (;;) {
    bootPicker(vmBootChoices, VM_BOOT_COUNT, selected, "HORIZON  /  UEFI BOOT PICKER",
               status, seconds, full);
    full = 0;
    L event = 0;
    if (bs[12]((void *)(L)(seconds ? 2 : 1), events, &event))
      break;
    if (event == 1) {
      if (--seconds == 0)
        break;
      continue;
    }

    unsigned short key[2] = {0, 0};
    if (input->read(input, key))
      continue;
    if (bootMove(key[0], &selected, VM_BOOT_COUNT)) {
      seconds = 0;
      status = 0;
    } else if ((key[1] >= '1' && key[1] <= '5') || key[1] == '\r') {
      if (key[1] != '\r')
        selected = key[1] - '1';
      if (selected == 4) {
        seconds = 0;
        status = status ? 0 : mode;
        continue;
      }
      vmBootMode(selected);
      break;
    } else if (key[0] == 23) { // Escape boots with the default settings.
      selected = 0;
      break;
    }
  }
  bs[14](timer);
  bootPicker(vmBootChoices, VM_BOOT_COUNT, selected, "HORIZON  /  UEFI BOOT PICKER",
             safeBoot ? "Starting Horizon in safe graphics mode" : "Starting Horizon...",
             0, 0);
  displayValid = 0;
}
#endif
