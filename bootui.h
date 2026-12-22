// The loader uses the firmware mode and event queue before ExitBootServices.
typedef struct {
  Fn reset, read;
  void *wait;
} BootInput;

enum { BOOT_INK = 0x101c32, BOOT_TEXT = 0xf3f8ff, BOOT_MUTED = 0xa2b4d2,
       BOOT_MINT = 0x71edcf };
static int safeGraphics;

static void paintBootMenu(int x, int y, int selected, int seconds) {
  for (int i = 0; i < 2; i++) {
    int row = y + 142 + i * 58;
    U bg = i == selected ? 0x26485a : 0x18283f;
    box(x + 24, row, 512, 46, bg);
    if (i == selected)
      box(x + 24, row, 4, 46, BOOT_MINT);
    txt(x + 41, row + 14, BOOT_TEXT, i ? "02    Safe graphics" : "01    Start Horizon");
    txt(x + 365, row + 14, BOOT_MUTED, i ? "GOP only" : "Auto-select");
  }
  char countdown[] = "Auto-start in 3";
  countdown[14] = '0' + seconds;
  box(x + 24, y + 270, 512, 20, BOOT_INK);
  txt(x + 24, y + 270, BOOT_MUTED, seconds ? countdown : "Arrows to select");
  txt(x + 306, y + 270, BOOT_MUTED, "Enter to boot  /  1, 2");
}

static void bootMenu(void *table, Fn *bs) {
  safeGraphics = 0;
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
  int x = (W - 560) / 2, y = (H - 320) / 2;
  box(x + 9, y + 12, 560, 320, 0x080e1a);
  box(x, y, 560, 320, BOOT_INK);
  box(x, y, 560, 3, BOOT_MINT);
  txt(x + 24, y + 26, BOOT_MINT, "A P E R T U M   /   U E F I");
  text(x + 24, y + 51, BOOT_TEXT, "Horizon", 2);
  txt(x + 24, y + 100, BOOT_MUTED, "BOOT MANAGER  /  X86-64");

  void *events[] = {input->wait, timer};
  int selected = 0, seconds = 3, automatic = 1, first = 1;
  for (;;) {
    paintBootMenu(x, y, selected, automatic ? seconds : 0);
    if (first) {
      presentDisplay(0, 0, W, H);
      first = 0;
    } else
      presentDisplay(x, y + 142, x + 560, y + 290);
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
      selected ^= 1;
      automatic = 0;
    } else if (key[1] == '1' || key[1] == '2' || key[1] == '\r') {
      safeGraphics = key[1] == '\r' ? selected : key[1] == '2';
      break;
    } else if (key[0] == 23) { // Escape: start with defaults.
      break;
    }
  }
  bs[14](timer);
  box(x + 24, y + 270, 512, 20, BOOT_INK);
  txt(x + 24, y + 270, BOOT_MINT,
      safeGraphics ? "STARTING  /  SAFE GRAPHICS" : "STARTING  /  HORIZON");
  presentDisplay(x, y + 270, x + 560, y + 290);
  displayValid = 0;
}
