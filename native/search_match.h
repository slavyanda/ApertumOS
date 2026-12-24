#ifndef APERTUM_SEARCH_MATCH
#define APERTUM_SEARCH_MATCH
#include "search_api.h"
#include "letters.h"
static int searchReply(ApdQuery *q,const unsigned char *data) {
  if (q->version!=APD_VERSION || !q->request || q->result || q->offset) return 0;
  if (q->method==APD_INIT) {
    if (q->uid || q->pid || q->bytes || q->nameBytes || q->termBytes) return 0;
  } else if (q->method==APD_SCAN) {
    SearchPattern pattern;
    if (!q->pid || q->uid>=32 || q->bytes>APD_INPUT || q->nameBytes>=sizeof q->name ||
        !searchCompile(&pattern,q->term,q->termBytes)) return 0;
    ApWord at=searchOffset(&pattern,data,q->bytes);
    if (at!=~0u) {
      q->result=APD_TEXT;
      q->offset=at;
    } else if (searchOffset(&pattern,q->name,q->nameBytes)!=~0u) q->result=APD_NAME;
  } else return 0;
  q->method|=APD_REPLY;
  return 1;
}
#endif
