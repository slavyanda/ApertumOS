// Fixed-width A1 ABI shared by the standalone interpreter and the scheduler.
// Keep this header independent of kernel globals, addresses and C libraries.
#ifndef APERTUM_A1_ENGINE_H
#define APERTUM_A1_ENGINE_H

typedef struct {
  U magic, size, crc, arch, minOS, rights, deps, count;
  char id[24], name[24], author[24], version[16], description[72];
  B reserved[64];
} Package;
typedef struct {
  B op, d, r, x;
  U k;
} Ins;
_Static_assert(sizeof(Package) == 256 && sizeof(Ins) == 8, "ABI");

enum { A1_MORE, A1_YIELD, A1_SLEEP, A1_EXIT, A1_FAULT, A1_CALL };
enum { A1_PID = 24, A1_SEND, A1_RECV };
static inline int a1HasIPC(const Package *p) {
  return p->minOS == 51 && p->rights == 3;
}
enum { A1_MAX_STEPS = 1024, A1_MAX_SLEEP = 8640000 };
typedef struct {
  U ticks, budget, used, status, delay;
  U pc, reg[16], key, seed;
  U bar[6];
  char output[6][55];
} A1Exchange;
_Static_assert(sizeof(A1Exchange) <= 4096, "A1 data page");

// Validation runs on install and again before each decoded instruction.
// In particular, x is an immediate for JE, a register for arithmetic.
static inline int a1ValidIns(const Package *p, Ins i) {
  if (i.op > A1_RECV || i.r >= 16 || i.d >= 16)
    return 0;
  if (i.op >= A1_PID) {
    if (!a1HasIPC(p) || i.k) return 0;
    if (i.op == A1_PID) return !i.r && !i.x;
    if (i.op == A1_SEND) return i.x < 16;
    return i.d != i.r && !i.x;
  }
  if (i.op >= 2 && i.op <= 6 && i.x >= 16)
    return 0;
  if (i.op >= 9 && i.op <= 12 && i.k >= p->count)
    return 0;
  if (i.op >= 15 && i.op <= 17 && i.d >= 6)
    return 0;
  if (i.op == 15) {
    if (i.k < 256 + p->count * 8 || i.k >= p->size)
      return 0;
    const B *text = (const B *)p + i.k;
    for (U j = 0; j < 55 && j < p->size - i.k; j++) {
      if (!text[j]) return j > 0;
      if (text[j] < 32 || text[j] > 126) return 0;
    }
    return 0;
  }
  if ((i.op == 17 || i.op == 18) && !i.k)
    return 0;
  return i.op != 14 || i.k <= A1_MAX_SLEEP;
}

static inline void unsignedStr(char *s, U n) {
  int j = 0;
  do {
    s[j++] = '0' + n % 10;
    n /= 10;
  } while (n);
  s[j] = 0;
  for (int i = 0; i < j / 2; i++) {
    char c = s[i];
    s[i] = s[j - i - 1];
    s[j - i - 1] = c;
  }
}

static inline void a1Step(A1Exchange *q, U *memory, const Package *pkg) {
  q->used = q->delay = 0;
  q->status = A1_FAULT;
  if (!q->budget || q->budget > A1_MAX_STEPS || !pkg->count ||
      pkg->count > 2048 || pkg->size > 32768 ||
      256 + pkg->count * 8 > pkg->size)
    return;
  for (U budget = q->budget; budget; budget--) {
    if (q->pc >= pkg->count)
      return;
    Ins i = ((const Ins *)(pkg + 1))[q->pc++];
    q->used++;
    if (!a1ValidIns(pkg, i))
      return;
    U d = i.d, r = q->reg[i.r], x = i.x, k = i.k, *v = q->reg;
    switch (i.op) {
    case 0:
      q->status = A1_EXIT;
      return;
    case 1:
      v[d] = k;
      break;
    case 2:
      v[d] = r + v[x];
      break;
    case 3:
      v[d] = r - v[x];
      break;
    case 4:
      v[d] = r * v[x];
      break;
    case 5:
      if (!v[x]) return;
      v[d] = r / v[x];
      break;
    case 6:
      if (!v[x]) return;
      v[d] = r % v[x];
      break;
    case 7:
      v[d] = r;
      break;
    case 8:
      v[d] += k;
      break;
    case 9:
      q->pc = k;
      break;
    case 10:
      if (!v[d]) q->pc = k;
      break;
    case 11:
      if (v[d]) q->pc = k;
      break;
    case 12:
      if (v[d] == x) q->pc = k;
      break;
    case 13:
      v[d] = q->key;
      q->key = 0;
      break;
    case 14:
      q->delay = k;
      q->status = A1_SLEEP;
      return;
    case 15: {
      const char *text = (const char *)pkg + k;
      for (U j = 0; j < 55; j++)
        if (!(q->output[d][j] = text[j])) break;
      q->bar[d] = 0;
      break;
    }
    case 16:
      unsignedStr(q->output[d], r);
      q->bar[d] = 0;
      break;
    case 17:
      q->bar[d] = 1 + (r >= k ? 480 : (L)480 * r / k);
      break;
    case 18:
      q->seed = q->seed * 1664525 + 1013904223;
      v[d] = (q->seed >> 8) % k;
      break;
    case 19:
      if (r >= 16384) return;
      memory[r] = v[d];
      break;
    case 20:
      if (r >= 16384) return;
      v[d] = memory[r];
      break;
    case 21:
      for (U j = 0; j < 6; j++) {
        q->output[j][0] = 0;
        q->bar[j] = 0;
      }
      break;
    case 22:
      v[d] = q->ticks;
      break;
    case 23:
      q->status = A1_YIELD;
      return;
    case A1_PID:
    case A1_SEND:
    case A1_RECV:
      // No kernel identifiers or queue addresses in the exchange ABI.
      q->status = A1_CALL;
      return;
    default:
      return;
    }
  }
  q->status = A1_MORE;
}

#endif
