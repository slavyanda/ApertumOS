// Firmware-only picker input. Selection follows hover. A press and release
// must belong to the same tile and device, never to a replacement on hotplug.
typedef struct {
  void *handle;
  EfiSource source[2];
  int visible, pressed[2];
} BootPointer;

static int bootTile(int count, int x, int y) {
  int s = bootScale();
  int local = x - bootLeft(count, s);
  int top = bootTop(s);
  if (local < 0 || y < top || y >= top + 138 * s || local % (144 * s) >= 132 * s)
    return -1;
  int i = local / (144 * s);
  return i < count ? i : -1;
}

static BootPointer bootPointerInit(void *table) {
  mx = W / 2;
  my = H / 2;
  colors();
  return (BootPointer){.handle = *(void **)((B *)table + 40), .pressed = {-1,-1}};
}

enum { PICK_IDLE, PICK_MOVE, PICK_SELECT };

static int bootSample(BootPointer *cursor, int count, int *selected, int *pressed,
                      int wasDown, PointerSample sample) {
  int down = sample.buttons & 1;
  int x = clamp((sample.absolute ? 0 : mx) + sample.x, 0, W - 1);
  int y = clamp((sample.absolute ? 0 : my) + sample.y, 0, H - 1);
  if (x == mx && y == my && down == wasDown) return PICK_IDLE;
  mx = x;
  my = y;
  cursor->visible = 1;
  int tile = bootTile(count, x, y);
  if (tile >= 0) *selected = tile;
  if (down && !wasDown) *pressed = tile;
  if (!down && wasDown) {
    int click = tile >= 0 && tile == *pressed;
    *pressed = -1;
    if (click) return PICK_SELECT;
  }
  return PICK_MOVE;
}

static int bootPoll(BootPointer *cursor, Fn *bs, int count, int *selected) {
  int result = PICK_IDLE;
  for (int type = 0; type < 2; type++) {
    EfiSource *src = &cursor->source[type];
    PcPointer *p = efiFindPointer(bs, cursor->handle, type);
    if (p != src->device) cursor->pressed[type] = -1;
    int wasDown = src->buttons & 1;
    PointerSample sample;
    if (!efiReadPointer(src, p, type, W, H, &sample)) continue;
    int action = bootSample(cursor, count, selected, &cursor->pressed[type], wasDown, sample);
    if (action == PICK_SELECT) return action;
    if (action == PICK_MOVE) result = action;
  }
  return result;
}
