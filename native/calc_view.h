#ifndef APERTUM_CALC_VIEW_H
#define APERTUM_CALC_VIEW_H
// Only the key and rendered text cross the privilege boundary. Decimal
// registers and calculation history live in this window's private process.
typedef struct {
  unsigned int command, ready, error;
  char value[24], left[24], op[2];
  char tape[5][48], answers[5][24];
} CalcFrame;
enum { CALC_READY=0x31434c43 };

static inline int calcText(const char *s,unsigned int size) {
  for (unsigned int i=0;i<size;++i) {
    char c=s[i];
    if (!c) return 1;
    if (c!=' ' && c!='.' && c!='+' && c!='-' && c!='*' && c!='/' &&
        (c<'0' || c>'9')) return 0;
  }
  return 0;
}
static inline int calcValid(const CalcFrame *v) {
  if (v->ready!=CALC_READY || v->error>2 || !calcText(v->value,sizeof v->value) ||
      !calcText(v->left,sizeof v->left) || !calcText(v->op,sizeof v->op)) return 0;
  for (int i=0;i<5;++i)
    if (!calcText(v->tape[i],sizeof v->tape[i]) ||
        !calcText(v->answers[i],sizeof v->answers[i])) return 0;
  return 1;
}
#endif
