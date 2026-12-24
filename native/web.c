// One parse per address space. The caller maps at most WEB_LIMIT immutable
// input bytes. Only the bounded UTF-8 result may be consumed by the shell.
typedef unsigned char B;
typedef unsigned int U;
#include "../webtext.h"
__attribute__((section(".entry")))
void start(U *q, char *out, const B *input) {
  if (q[0]>WEB_LIMIT || q[1]>1) return;
  webExtract(out,input,q[0],q[1],0);
  U i=0;
  while (i<WEB_TEXT_CAP && out[i]) ++i;
  q[2]=i;
  q[3]=0x31424557; // WEB1
}
