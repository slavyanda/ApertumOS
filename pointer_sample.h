#ifndef APERTUM_POINTER_SAMPLE
#define APERTUM_POINTER_SAMPLE
// One complete input frame. x/y are pixels for absolute input or signed
// deltas for relative input. Positive wheel values scroll towards the bottom.
typedef struct {
  int x, y, absolute, buttons, wheel;
} PointerSample;

static int pointerPixelAt(L value, L low, L high, int size) {
  if (value <= low) return 0;
  if (value >= high) return size - 1;
  L offset = value - low, range = high - low;
  // Bound the product even for 64-bit firmware ranges.
  while (range > 0xffffffffu) {
    range >>= 1;
    offset >>= 1;
  }
  return (int)((offset * (size - 1) + range / 2) / range);
}
#endif
