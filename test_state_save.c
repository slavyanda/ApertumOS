// Exercise the retry strategy of the externally built APX1 checklist.
// The actual AFS revision checks are covered by test_apx_driver.h.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native/app.h"

static ApWord saves,yields,first,second,failAt;
static unsigned char value[AP_TEXT];

static ApWord fakeCall(ApCall *q,ApWord op,ApWord bytes,ApWord revision,ApWord reserved) {
  assert(!reserved);
  if (op==AP_YIELD) {
    assert(saves==1 && bytes==0 && revision==0 && yields<10);
    memset(q,0x33,sizeof *q);
    return ++yields==failAt?AP_DENIED:AP_OK;
  }
  assert(op==AP_STATE_SAVE && revision==77 && bytes==sizeof value);
  assert(!memcmp(q->data,value,bytes));
  assert((!saves && !yields) || (saves==1 && yields==10));
  memset(q,0x55,sizeof *q);
  ApWord result=++saves==1?first:second;
  q->arg[0]=result==AP_OK?78:77;
  return result;
}
#define call fakeCall
#include "examples/state_save.h"
#undef call

int main(void) {
  ApCall q={0};
  for (ApWord i=0;i<sizeof value;i++) value[i]=(unsigned char)(i*11+19);
  assert(saveState(&q,value,AP_TEXT+1,77)==AP_BAD && !saves && !yields);
  for (first=AP_OK;first<=AP_BUSY;first++) {
    for (second=AP_OK;second<=AP_BUSY;second++) {
      saves=yields=0;
      ApWord expected=first==AP_BUSY?second:first;
      assert(saveState(&q,value,AP_TEXT,77)==expected);
      assert(q.arg[0]==(expected==AP_OK?78:77));
      assert(saves==(first==AP_BUSY?2u:1u));
      assert(yields==(first==AP_BUSY?10u:0u));
    }
  }
  first=AP_BUSY;
  for (failAt=1;failAt<=10;failAt++) {
    saves=yields=0;
    assert(saveState(&q,value,AP_TEXT,77)==AP_BUSY && yields==failAt && saves==1);
  }
  puts("PASS AKV1 retry, same revision, intact body, 64 result pairs and 10 failed yields");
}
