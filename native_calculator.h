#include "native/calc_view.h"
NATIVE_EMBED(calc);
typedef struct {
  NativeTask task;
  CalcFrame display;
} CalcWindow;
static CalcWindow calc;
static U calcKeys,calcFaults,calcContexts;

static void calcDispose(CalcWindow *v) {
  if (v->task.space) {
    nativeDrop(&v->task);
    --calcContexts;
  }
  memset(&v->display,0,sizeof v->display);
  v->display.value[0]='0';
}
static void calcInput(char key) {
  if (!key) return;
  if (key=='c' || key=='C') { calcDispose(&calc); return; }
  if (!calc.task.space) {
    if (!nativeStart(&calc.task,NATIVE_IMAGE(calc))) goto fail;
    ++calcContexts;
  }
  CalcFrame *q=(CalcFrame *)calc.task.space->data;
  q->command=(B)key;
  q->ready=0;
  if (nativeResume(&calc.task,10)!=NATIVE_CALL || !calcValid(q)) goto fail;
  calc.display=*q;
  ++calcKeys;
  return;
fail:
  ++calcFaults;
  calcDispose(&calc);
  calc.display.error=3;
}
