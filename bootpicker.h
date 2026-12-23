// Shared GOP picker. Each loader supplies its own actions and timeouts.
enum { BOOT_USB, BOOT_DRIVE, BOOT_DISPLAY, BOOT_SHIELD, BOOT_DIAG, BOOT_INSTALL,
       BOOT_POWER, BOOT_EXIT };
enum { PICK_TEXT = 0xf2f7ff, PICK_MUTED = 0xa2b4d2, PICK_ACCENT = 0x80e5ff };

typedef struct {
  char key;
  int icon;
  const char *label, *detail;
} BootChoice;

static int bootMove(int scan, int *selected, int count) {
  if (scan < 1 || scan > 4)
    return 0;
  *selected = (*selected + (scan == 1 || scan == 4 ? count - 1 : 1)) % count;
  return 1;
}

static void bootCentered(int y, int scale, U color, const char *label) {
  text((W - length(label) * 9 * scale) / 2, y, color, label, scale);
}

static void bootIcon(int x, int y, int s, int icon, U color) {
  static const char shapes[][12 * 12 + 1] = {
    // USB
    "............" "...######..." "...#.##.#..." "...#.##.#..."
    "...######..." "..########.." "..#......#.." "..#......#.."
    "..#......#.." "..########.." "............" "............",
    // Drive
    "............" "..########.." ".##......##." ".#........#."
    ".#........#." ".#........#." "############" "#..........#"
    "#.......##.#" "#..........#" "############" "............",
    // Display
    "............" "############" "#..........#" "#..........#"
    "#..........#" "#..........#" "#..........#" "############"
    ".....##....." ".....##....." "...######..." "............",
    // Shield
    "....####...." "..########.." ".##......##." ".#........#."
    ".#.....#..#." ".#....#...#." ".#.#.#....#." ".#..#.....#."
    "..#......#.." "...#....#..." "....####...." ".....##.....",
    // Diagnostics
    "............" "############" "#..........#" "#......#...#"
    "#...#..##..#" "#####.#.####" "#....##....#" "#....#.....#"
    "#..........#" "############" "............" "............",
    // Install
    ".....##....." ".....##....." ".....##....." "..#..##..#.."
    "...######..." "....####...." ".....##....." "............"
    "##........##" "##........##" "############" "............",
    // Power
    ".....##....." "..#..##..#.." ".##..##..##." ".#...##...#."
    "##...##...##" "##........##" "##........##" "##........##"
    ".#........#." ".##......##." "..###..###.." "....####....",
    // Exit
    "............" ".#######...." ".#.........."
    ".#......#..." ".#.......#.." ".#..########"
    ".#..########" ".#.......#.." ".#......#..."
    ".#.........." ".#######...." "............"
  };
  const char *pixel = shapes[icon];
  for (int j = 0; j < 12; j++)
    for (int i = 0; i < 12; i++)
      if (*pixel++ == '#')
        box(x + i * s, y + j * s, s, s, color);
}

static void bootWallpaper(void) {
  for (int y = 0; y < H; y++) {
    int sy = y * 720 / H;
    U base = mix(0x070b17, 0x11192d, sy * 256 / 720);
    for (int x = 0; x < W; x++) {
      int dx = (x - W / 2) * 720 / H, dy = sy - 290;
      int glow = 164 - dx * dx / 1900 - dy * dy / 270;
      dot(x, y, mix(base, 0x214578, glow));
    }
  }
  U star = 78;
  for (int i = 0; i < 110; i++) {
    star = star * 1664525u + 1013904223u;
    int x = (star >> 16) % W, y = (star & 65535) % (H * 2 / 3);
    dot(x, y, i % 9 ? 0x436084 : 0x9abfea);
  }
}

static int bootScale(void) { return min(3, min(W / 912, H / 530)); }
static int bootLeft(int count, int scale) { return (W - (count * 144 - 12) * scale) / 2; }
static int bootTop(int scale) { return H / 2 - 16 * scale; }

static void bootPicker(const BootChoice *items, int count, int selected,
                       const char *edition, const char *status, int seconds, int full) {
  int s = bootScale(), left = bootLeft(count, s), y = bootTop(s);
  L updateBytes = (L)W * 246 * s * sizeof(U);
  if (full) {
    bootWallpaper();
    int mark = y - 179 * s;
    for (int i = 0; i < 29; i++) {
      int half = 14 - (i < 14 ? 14 - i : i - 14);
      box(W / 2 - half * s, mark + i * s, (1 + half * 2) * s, s, PICK_ACCENT);
    }
    bootCentered(mark + 5 * s, s, 0x13263e, "A");
    bootCentered(y - 136 * s, min(3, 2 * s), PICK_TEXT, "ApertumOS");
    bootCentered(y - 83 * s, s, PICK_MUTED, edition);
    memcpy(wall + y * W, buf[0] + y * W, updateBytes);
  } else
    memcpy(buf[0] + y * W, wall + y * W, updateBytes);
  for (int i = 0; i < count; i++) {
    int x = left + i * 144 * s, active = i == selected;
    U fill = active ? 0x17314b : 0x111b2d;
    glass(x, y, 132 * s, 138 * s, 14 * s, active ? PICK_ACCENT : 0x2a3952, 256);
    glass(x + 2 * s, y + 2 * s, 128 * s, 134 * s, 12 * s, fill, 256);
    char key[] = {items[i].key, 0};
    glass(x + 10 * s, y + 10 * s, 21 * s, 22 * s, 4 * s,
          active ? 0x29536d : 0x24324a, 256);
    text(x + 16 * s, y + 12 * s, PICK_TEXT, key, s);
    bootIcon(x + 42 * s, y + 39 * s, 4 * s, items[i].icon,
             active ? PICK_ACCENT : 0xa4bddd);
    text(x + (132 - length(items[i].label) * 9) * s / 2, y + 103 * s,
         PICK_TEXT, items[i].label, s);
  }

  int panel = (W - 576 * s) / 2;
  glass(panel, y + 162 * s, 576 * s, 84 * s, 14 * s, 0x101a2d, 256);
  bootCentered(y + 174 * s, s, PICK_TEXT, status ? status : items[selected].detail);
  char countdown[] = "Starting automatically in 3";
  countdown[sizeof countdown - 2] = '0' + seconds;
  bootCentered(y + 205 * s, s, seconds ? PICK_ACCENT : PICK_MUTED,
               seconds ? countdown : "Click a tile   /   Arrows + Enter   /   Key: shortcut");
  if (seconds) {
    int bar = 90 * s;
    box((W - bar) / 2, y + 236 * s, bar, 2 * s, 0x283b53);
    box((W - bar) / 2, y + 236 * s, bar * seconds / 3, 2 * s, PICK_ACCENT);
  }
  if (full || !displayValid)
    presentDisplay(0, 0, W, H);
  else
    presentDisplay(min(left, panel), y, W - min(left, panel), y + 246 * s);
}
