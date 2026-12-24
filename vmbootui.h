#include "native_version.h"
static const BootChoice vmBootChoices[] = {
#ifdef APERTUM_LIVE
  {'1', BOOT_USB, "Live desktop", "Try ApertumOS without saving changes"},
#else
  {'1', BOOT_DRIVE, "Native " NATIVE_VERSION, "Start ApertumOS with automatic video settings"},
#endif
  {'2', BOOT_DISPLAY, "1024 x 768", "Start ApertumOS at 1024 x 768 if available"},
  {'3', BOOT_DISPLAY, "1280 x 720", "Start ApertumOS at 1280 x 720 if available"},
  {'4', BOOT_SHIELD, "Safe graphics", "Use the firmware framebuffer only"},
  {'5', BOOT_DIAG, "Diagnostics", "Show the current UEFI video mode"},
#ifdef APERTUM_INSTALLER
  {'I', BOOT_INSTALL, "Install to SSD", "Check or format a SATA or NVMe disk"},
#endif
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
// Use the firmware input event and a periodic timer before ExitBootServices.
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
  BootPointer cursor = bootPointerInit(table);
  int polling = efiFindPointer(bs, cursor.handle, 0) || efiFindPointer(bs, cursor.handle, 1);
  int hz = polling ? 100 : 1, remaining = hz;
  if (bs[11](timer, 1, (L)10000000 / hz)) {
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
    bootPicker(vmBootChoices, VM_BOOT_COUNT, selected, "NATIVE " NATIVE_VERSION "  /  UEFI BOOT PICKER",
               status, seconds, full);
    full = 0;
    if (cursor.visible) pointerFrame();
    unsigned short key[2] = {0, 0};
    for (;;) {
      L event = 0;
      if (bs[12]((void *)(L)(seconds || polling ? 2 : 1), events, &event))
        goto done;
      if (!event) {
        if (!input->read(input, key)) break;
        continue;
      }
      if (polling) {
        int action = bootPoll(&cursor, bs, VM_BOOT_COUNT, &selected);
        if (action) {
          seconds = 0;
          status = 0;
          if (action == PICK_SELECT) key[1] = '\r';
          break;
        }
      }
      if (seconds && !--remaining) {
        remaining = hz;
        if (!--seconds) goto done;
        break;
      }
    }
#ifdef APERTUM_INSTALLER
    if (key[1]=='i' || key[1]=='I' || (key[1]=='\r' && selected==5)) {
      ssdRequested=1;
      selected=5;
      break;
    }
#endif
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
done:
  bs[14](timer);
  bootPicker(vmBootChoices, VM_BOOT_COUNT, selected, "NATIVE " NATIVE_VERSION "  /  UEFI BOOT PICKER",
             safeBoot ? "Starting ApertumOS in safe graphics mode" : "Starting ApertumOS...",
             0, 0);
  displayValid = 0;
}
#endif
