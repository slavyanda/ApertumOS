#include "font.h"
int _fltused = 0;
typedef unsigned char B;
typedef unsigned int U;
typedef unsigned long long L;
void *memset(void *p, int v, L n) {
  B *q = p;
  while (n--)
    *q++ = v;
  return p;
}
void *memcpy(void *p, const void *s, L n) {
  B *q = p;
  const B *r = s;
  while (n--)
    *q++ = *r++;
  return p;
}
L strlen(const char *s) {
  L n = 0;
  while (s[n])
    n++;
  return n;
}
int memcmp(const void *p, const void *q, L n) {
  const B *a = p, *b = q;
  for (L i = 0; i < n; i++)
    if (a[i] != b[i])
      return a[i] - b[i];
  return 0;
}
#include "bsd_lib.h"
void *memmove(void *p, const void *q, L n) {
  B *a = p;
  const B *b = q;
  if ((L)a < (L)b)
    return memcpy(p, q, n);
  while (n) {
    n--;
    a[n] = b[n];
  }
  return p;
}
typedef L (*Fn)(void *, ...);
typedef struct {
  U ver, w, h, format, mask[4], pitch;
} Info;
typedef struct {
  U count, current;
  Info *i;
  L size;
  U *fb;
  L bytes;
} Mode;
typedef struct {
  Fn query, set, blt;
  Mode *m;
} GOP;
static U *video, pitch, swapRGB;
static B map[512 * 1024];
static L ram;

typedef void (*Reset)(U, L, L, void *);
#include "acpi.h"
static Reset resetSystem;
#include "display.h"
#include "bootconsole.h"
#include "pcsetup.h"
#include "pcmain.h"
