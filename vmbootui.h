// The loader uses the firmware mode and event queue before ExitBootServices.
typedef struct {
  Fn reset, read;
  void *wait;
} BootInput;

enum { BOOT_INK = 0x101c32, BOOT_TEXT = 0xf3f8ff, BOOT_MUTED = 0xa2b4d2,
       BOOT_MINT = 0x71edcf, BOOT_CHOICES = 5, BOOT_FOOTER = 406 };
static void paintBootMenu(int x, int y, int selected, int seconds, int diagnostics) {
  const char *labels[] = {"01    Start Horizon", "02    Video 1024 x 768",
                          "03    Video 1280 x 720", "04    Safe graphics",
                          "05    Boot diagnostics"};
  for (int i = 0; i < BOOT_CHOICES; i++) {
    int row = y + 142 + i * 48;
    U bg = i == selected ? 0x26485a : 0x18283f;
    box(x + 24, row, 512, 38, bg);
    if (i == selected)
      box(x + 24, row, 4, 38, BOOT_MINT);
    txt(x + 41, row + 10, BOOT_TEXT, labels[i]);
  }
  char countdown[] = "Auto-start in 3";
  countdown[14] = '0' + seconds;
  box(x + 24, y + BOOT_FOOTER, 512, 20, BOOT_INK);
  if (diagnostics) {
    int end = txt(x + 24, y + BOOT_FOOTER, BOOT_MUTED, "UEFI GOP  /  ");
    end = txt(end, y + BOOT_FOOTER, BOOT_TEXT, num(W));
    end = txt(end, y + BOOT_FOOTER, BOOT_MUTED, " x ");
    txt(end, y + BOOT_FOOTER, BOOT_TEXT, num(H));
  } else
    txt(x + 24, y + BOOT_FOOTER, BOOT_MUTED, seconds ? countdown : "Arrows to select");
  txt(x + 306, y + BOOT_FOOTER, BOOT_MUTED, "Enter to boot  /  1-5");
}

static void vmBootMenu(void *table, Fn *bs) {
  safeBoot = requestedWidth = 0;
  BootInput *input = *(BootInput **)((B *)table + 48);
  void *timer = 0;
  if (!input || !input->read || !input->wait ||
      bs[10]((void *)0x80000000u, (L)0, (void *)0, (void *)0, &timer))
    return;
  if (bs[11](timer, 1, (L)10000000)) { // Tick once per second.
    bs[14](timer);
    return;
  }

  for (int row = 0; row < H; row++) {
    U light = 28 * row / H;
    box(0, row, W, 1, 0x080f20 + light * 0x010101);
  }
  int x = (W - 560) / 2, y = (H - 456) / 2;
  box(x + 9, y + 12, 560, 456, 0x080e1a);
  box(x, y, 560, 456, BOOT_INK);
  box(x, y, 560, 3, BOOT_MINT);
  txt(x + 24, y + 26, BOOT_MINT, "A P E R T U M   /   U E F I");
  text(x + 24, y + 51, BOOT_TEXT, "Horizon", 2);
  txt(x + 24, y + 100, BOOT_MUTED, "BOOT MANAGER  /  X86-64");

  void *events[] = {input->wait, timer};
  int selected = 0, seconds = 3, automatic = 1, first = 1, diagnostics = 0;
  for (;;) {
    paintBootMenu(x, y, selected, automatic ? seconds : 0, diagnostics);
    if (first) {
      presentDisplay(0, 0, W, H);
      first = 0;
    } else
      presentDisplay(x, y + 142, x + 560, y + BOOT_FOOTER + 20);
    L event = 0;
    if (bs[12]((void *)(L)(automatic ? 2 : 1), events, &event))
      break;
    if (event == 1) {
      if (--seconds == 0)
        break;
      continue;
    }

    unsigned short key[2] = {0, 0};
    if (input->read(input, key))
      continue;
    if (key[0] == 1 || key[0] == 2) {
      selected = (selected + (key[0] == 1 ? BOOT_CHOICES - 1 : 1)) % BOOT_CHOICES;
      automatic = diagnostics = 0;
    } else if ((key[1] >= '1' && key[1] <= '5') || key[1] == '\r') {
      if (key[1] != '\r')
        selected = key[1] - '1';
      if (selected == 4) {
        automatic = 0;
        diagnostics ^= 1;
        continue;
      }
      safeBoot = selected == 3;
      requestedWidth = selected == 1 || safeBoot ? 1024 : selected == 2 ? 1280 : 0;
      break;
    } else if (key[0] == 23) { // Escape: start with defaults.
      break;
    }
  }
  bs[14](timer);
  box(x + 24, y + BOOT_FOOTER, 512, 20, BOOT_INK);
  txt(x + 24, y + BOOT_FOOTER, BOOT_MINT,
      safeBoot ? "STARTING  /  SAFE GRAPHICS" : "STARTING  /  HORIZON");
  presentDisplay(x, y + BOOT_FOOTER, x + 560, y + BOOT_FOOTER + 20);
  displayValid = 0;
}
