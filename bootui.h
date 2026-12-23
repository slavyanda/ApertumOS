// VM setup keeps the firmware console for installer prompts and as a GOP fallback.
static void bootMenu(void *table, Fn *bs, int graphics) {
  console = *(Fn **)((B *)table + 64);
  keys = *(Fn **)((B *)table + 48);
  services = bs;
  if (!console || !keys)
    return;

  BootPointer cursor = bootPointerInit(table);
  int selected = 0, redraw = 1, full = 1;
  for (;;) {
    if (redraw) {
      if (graphics) {
        bootPicker(vmBootChoices, VM_BOOT_COUNT, selected, "HORIZON  /  VM INSTALLER",
                   0, 0, full);
        if (cursor.visible) pointerFrame();
        full = 0;
      } else {
        console[6](console);
        SAY("ApertumOS Horizon  /  UEFI setup\r\n\r\n"
            "1  Live desktop     2  Video 1024 x 768    3  Video 1280 x 720\r\n"
            "4  Safe graphics    5  Boot diagnostics  I  Install to blank IDE0\r\n\r\n");
        unsigned short key[] = {vmBootChoices[selected].key, 0};
        SAY("Selected: "); say16(key); SAY("   Enter to confirm\r\n");
      }
      redraw = 0;
    }

    int c = pollBootKey();
    if (graphics && c < 0) {
      int action = bootPoll(&cursor, bs, VM_BOOT_COUNT, &selected);
      if (action == PICK_MOVE) {
        redraw = 1;
        continue;
      }
      if (action == PICK_SELECT) c = '\r';
    }
    if (c < 0) {
      bs[31]((void *)10000);
      continue;
    }
    if (c >= '1' && c <= '5')
      selected = c - '1';
    else if (c == 0x10017 || c == 27)
      selected = 0;
    else if (c == 'I' || c == 'i')
      selected = VM_BOOT_COUNT - 1;
    else if (c != '\r' && !bootMove(c - 0x10000, &selected, VM_BOOT_COUNT))
      continue;

    if (c == '\r' && selected < 4) {
      vmBootMode(selected);
      break;
    }
    if (c == 'I' || c == 'i' || c == '\r') {
      console[6](console);
      if (selected == 4) {
        SAY("ApertumOS boot diagnostics\r\nUEFI boot services available.\r\n");
        if (graphics)
          SAY("GOP framebuffer detected.\r\n");
        else
          SAY("No compatible GOP framebuffer.\r\n");
        SAY("Press Enter to return.\r\n");
        while (key16() != '\r') {}
      } else {
        installDisk();
        SAY("Press any key for menu.");
        key16();
      }
      full = 1;
      displayValid = 0;
    }
    redraw = 1;
  }
  displayValid = 0;
}
