#ifdef APERTUM_NATIVE
#include "native_calculator.h"
#else
// Calculator: decimal input and results rounded to six fractional digits.
typedef long long Fixed;
#define UNIT 1000000LL
static struct {
  Fixed value, left;
  int places, replace, error, negative;
  char op;
  char tape[5][48], answers[5][32];
} calc;
static void formatValue(char *s, Fixed v, int digits) {
  if (v < 0) {
    *s++ = '-';
    v = -v;
  }
  copy(s, num(v / UNIT));
  s += length(s);
  int fraction = v % UNIT;
  if (digits < 0) {
    digits = 6;
    for (int f = fraction; digits && !(f % 10); f /= 10)
      digits--;
    if (!digits)
      return;
  }
  *s++ = '.';
  for (int d = 100000; digits--; d /= 10)
    *s++ = '0' + fraction / d % 10;
  *s = 0;
}
static void calcInput(char c) {
  if (c == 'c' || c == 'C') {
    memset(&calc, 0, sizeof calc);
    calc.places = -1;
    return;
  }
  if (calc.error) {
    if (c < '0' || c > '9')
      return;
    calcInput('c');
  }
  if (c == ',')
    c = '.';
  if (c == 'x' || c == 'X')
    c = '*';
  if ((c >= '0' && c <= '9') || c == '.') {
    if (calc.replace) {
      calc.replace = calc.negative = 0;
      calc.value = 0;
      calc.places = -1;
    }
    if (c == '.') {
      if (calc.places < 0)
        calc.places = 0;
      return;
    }
    int sign = calc.negative ? -1 : 1;
    if (calc.places < 0) {
      if (calc.value * sign < 100000000LL * UNIT)
        calc.value = calc.value * 10 + sign * (c - '0') * UNIT;
    } else if (calc.places < 6) {
      int scale = 100000;
      for (int j = 0; j < calc.places; j++)
        scale /= 10;
      calc.places++;
      calc.value += sign * (c - '0') * scale;
    }
    return;
  }
  if (c == '<') {
    if (calc.replace)
      return;
    if (calc.places < 0)
      calc.value = calc.value / (10 * UNIT) * UNIT;
    else if (calc.places-- > 0) {
      int scale = UNIT;
      for (int i = 0; i < calc.places; i++)
        scale /= 10;
      calc.value = calc.value / scale * scale;
    }
    return;
  }
  if (c == '~') {
    if (calc.replace && calc.op) {
      calc.value = 0;
      calc.places = -1;
      calc.replace = 0;
    }
    calc.negative = !calc.negative;
    calc.value = -calc.value;
    return;
  }
  if (c == '%') {
    double fraction = calc.value / 100.0;
    if (calc.op == '+' || calc.op == '-')
      fraction *= calc.left / (double)UNIT;
    if (fraction >= 999999999999999.5 || fraction <= -999999999999999.5) {
      calc.error = 2;
      return;
    }
    calc.value = (Fixed)(fraction + (fraction < 0 ? -0.5 : 0.5));
    calc.negative = calc.value < 0;
    calc.places = -1;
    calc.replace = !calc.op;
    return;
  }
  if (c != '+' && c != '-' && c != '*' && c != '/' && c != '=')
    return;
  if (calc.op && calc.replace && c != '=') {
    calc.op = c;
    return;
  }
  if (calc.op) {
    if (calc.op == '/' && !calc.value) {
      calc.error = 1;
      return;
    }
    double a = calc.left, b = calc.value;
    double r = calc.op == '+'   ? a + b
               : calc.op == '-' ? a - b
               : calc.op == '*' ? a * b / UNIT
                                : a * UNIT / b;
    if (r >= 999999999999999.5 || r <= -999999999999999.5) {
      calc.error = 2;
      return;
    }
    for (int i = 4; i; i--) {
      copy(calc.tape[i], calc.tape[i - 1]);
      copy(calc.answers[i], calc.answers[i - 1]);
    }
    char *t = calc.tape[0];
    formatValue(t, calc.left, -1);
    char op[] = {' ', calc.op, ' ', 0};
    copy(t + length(t), op);
    formatValue(t + length(t), calc.value, -1);
    calc.value = (Fixed)(r + (r < 0 ? -0.5 : 0.5));
    formatValue(calc.answers[0], calc.value, -1);
  }
  calc.negative = calc.value < 0;
  calc.left = calc.value;
  calc.op = c == '=' ? 0 : c;
  calc.replace = 1;
  calc.places = -1;
}
#endif
static void calculator(int x, int y, int click) {
  static char *labels[] = {"C", "<", "+/-", "/", "7", "8", "9", "*", "4", "5",
                           "6", "-", "1",   "2", "3", "+", "%", "0", ".", "="};
  char *keys = "c<~/789*456-123+%0.=";
  if (!click) {
#ifdef APERTUM_NATIVE
    CalcFrame *v=&calc.display;
    char *out=v->value;
    card(x,y,370,82,ink);
    if (*v->op) txt(txt(x+16,y+8,muted,v->left)+10,y+8,mint,v->op);
    if (v->error)
      txt(x+15,y+40,0xffac99,
          v->error==3 ? "Процесс недоступен" :
          v->error==1 ? "Деление на ноль" : "Число слишком велико");
#else
    char out[32];
    if (calc.negative && !calc.value) {
      out[0] = 45;
      formatValue(out + 1, 0, calc.places);
    } else
      formatValue(out, calc.value, calc.places);
    card(x, y, 370, 82, ink);
    if (calc.op) {
      char left[32], op[] = {calc.op, 0};
      formatValue(left, calc.left, -1);
      txt(txt(x + 16, y + 8, muted, left) + 10, y + 8, mint, op);
    }
    if (calc.error)
      txt(x + 15, y + 40, 0xffac99,
          calc.error == 1 ? "Деление на ноль" : "Число слишком велико");
#endif
    else
      text(x + 350 - length(out) * 18, y + 31, white, out, 2);
    txt(x + 393, y + 6, mint, "ИСТОРИЯ");
#ifdef APERTUM_NATIVE
    char (*tape)[48]=v->tape;
    char (*answers)[24]=v->answers;
#else
    char (*tape)[48]=calc.tape;
    char (*answers)[32]=calc.answers;
#endif
    if (!*tape[0])
      txt(x + 393, y + 46, muted, "Нет вычислений");
    for (int i = 0; i < 5 && *tape[i]; i++) {
      int v = y + 40 + i * 54;
      txt(x + 393, v, muted, clipName(tape[i], 20));
      txt(x + 393, v + 20, white, answers[i]);
    }
    txt(x + 393, y + 316, muted, "C   Очистить");
  }
  for (int i = 0; i < 20; i++) {
    int u = x + (i % 4) * 94, v = y + 94 + (i / 4) * 50;
    if (click) {
      if (hit(u, v, 88, 43))
        calcInput(keys[i]);
      continue;
    }
    U bg = i == 19             ? mint
           : hit(u, v, 88, 43) ? mix(light, mint, 50)
           : i % 4 == 3        ? light
                               : ink;
    card(u, v, 88, 43, bg);
    txt(u + 44 - length(labels[i]) * 9 / 2, v + 12,
        i == 19      ? ink
        : i < 3      ? 0xffbaaa
        : i % 4 == 3 ? mint
                     : white,
        labels[i]);
  }
}

// Two small board games. Light boards are generated by legal moves from zero.
static struct {
  int mode, turns, first, second, focus;
  U bits;
  B deck[16];
} game;
static U cross(int i) {
  U b = 1u << i;
  return b ^ (i % 5 ? b >> 1 : 0) ^ (i % 5 < 4 ? b << 1 : 0) ^ (b >> 5) ^
         ((b << 5) & 0x1ffffff);
}
static void newGame(int mode) {
  memset(&game, 0, sizeof game);
  game.mode = mode;
  game.first = game.second = -1;
  for (int i = 0; i < 16; i++) {
    int j = rnd() % (i + 1);
    game.deck[i] = game.deck[j];
    game.deck[j] = i / 2;
  }
  if (mode)
    do {
      for (int j = 0; j < 9; j++)
        game.bits ^= cross(rnd() % 25);
    } while (!game.bits);
}
static int won(void) { return game.mode ? !game.bits : game.bits == 65535; }
static void play(int i) {
  if (won())
    return;
  game.focus = i;
  if (game.mode) {
    game.bits ^= cross(i);
    game.turns++;
    return;
  }
  if (game.bits & (1u << i))
    return;
  if (game.second >= 0)
    game.first = game.second = -1;
  if (i == game.first)
    return;
  if (game.first < 0) {
    game.first = i;
    return;
  }
  game.turns++;
  if (game.deck[i] == game.deck[game.first]) {
    game.bits |= (1u << i) | (1u << game.first);
    game.first = -1;
  } else
    game.second = i;
}
static void games(int x, int y, int click) {
  int n = game.mode ? 5 : 4, side = 320 / n;
  if (click) {
    if (hit(x + 348, y, 105, 34))
      newGame(0);
    if (hit(x + 461, y, 112, 34))
      newGame(1);
    if (hit(x + 348, y + 275, 222, 34))
      newGame(game.mode);
  } else {
    button(x + 348, y, 105, "Пары", !game.mode);
    button(x + 461, y, 112, "Огни", game.mode);
    txt(x + 348, y + 63, mint,
        game.mode ? "Погасите все огни" : "Найдите все пары");
    txt(x + 348, y + 95, white,
        game.mode ? "Клик меняет клетку" : "Открывайте карточки");
    txt(x + 348, y + 118, white,
        game.mode ? "и четырёх соседей." : "по две за ход.");
    txt(x + 348, y + 160, muted, "Стрелки и Enter");
    txt(txt(x + 348, y + 196, white, "Ходов   "), y + 196, mint,
        num(game.turns));
    if (won())
      txt(x + 348, y + 231, mint, "Победа!");
    button(x + 348, y + 275, 222, "R   Новая игра", 1);
  }
  for (int i = 0; i < n * n; i++) {
    int u = x + i % n * side, v = y + i / n * side, w = side - 6;
    if (click) {
      if (hit(u, v, w, w))
        play(i);
      continue;
    }
    int show = (game.bits >> i) & 1;
    U colors[] = {0xffc882, 0xa6e6ff, 0xd7b4ff, 0xffadc3,
                  0x93efcb, 0xe3f68e, 0x98baff, 0xff9f81};
    int face = !game.mode && (show || game.first == i || game.second == i);
    if (hit(u, v, w, w) || game.focus == i)
      card(u - 2, v - 2, w + 4, w + 4, mint);
    card(u, v, w, w,
         face                ? colors[game.deck[i]]
         : game.mode && show ? 0xffcd72
                             : light);
    if (!game.mode)
      text(u + 28, v + 18, face ? ink : muted,
           face ? num(game.deck[i] + 1) : "?", 2);
    else
      glass(u + 21, v + 21, 16, 16, 8, show ? 0xfff5cc : ink, 256);
  }
}
