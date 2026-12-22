// Rust apps receive the current theme and call Horizon's drawing primitives.
typedef struct {
  U white, muted, mint, ink, light;
} AppColors;

void calcInput(B c);
void calcWindow(int x, int y, int click, const AppColors *colors);
void gamesReset(void);
void gamesKey(int key, B c);
void gamesWindow(int x, int y, int click, const AppColors *colors);

static void calculator(int x, int y, int click) {
  const AppColors colors = {white, muted, mint, ink, light};
  calcWindow(x, y, click, &colors);
}

static void games(int x, int y, int click) {
  const AppColors colors = {white, muted, mint, ink, light};
  gamesWindow(x, y, click, &colors);
}
