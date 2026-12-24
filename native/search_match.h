#ifndef APERTUM_SEARCH_MATCH
#define APERTUM_SEARCH_MATCH
#include "search_api.h"
// One codepoint at a time. Folding ASCII and Russian preserves the UTF-8
// byte width. Unsupported controls and broken pairs break the match.
typedef struct {
  ApWord text[APD_TERM],failure[APD_TERM],bytes,count;
} SearchPattern;
static ApWord searchLetter(const unsigned char *p,ApWord size,ApWord *at) {
  ApWord c=p[(*at)++];
  if (c>='A' && c<='Z') return c+32;
  if (c>=32 && c<127) return c;
  if ((c==208 || c==209) && *at<size && (p[*at]&192)==128) {
    c=((c&31)<<6)|(p[(*at)++]&63);
    if (c==0x401 || c==0x451) return 0x451;
    if (c>=0x410 && c<=0x42f) return c+32;
    if (c>=0x430 && c<=0x44f) return c;
  }
  return 0;
}
// KMP gives a linear bound even on repeated prefixes.
static int searchCompile(SearchPattern *pattern,const unsigned char *p,ApWord bytes) {
  if (!bytes || bytes>APD_TERM) return 0;
  pattern->bytes=bytes;
  pattern->count=0;
  for (ApWord pos=0;pos<bytes;) {
    ApWord c=searchLetter(p,bytes,&pos);
    if (!c) return 0;
    ApWord i=pattern->count++;
    pattern->text[i]=c;
    ApWord k=i?pattern->failure[i-1]:0;
    while (k && c!=pattern->text[k]) k=pattern->failure[k-1];
    pattern->failure[i]=k+(i && c==pattern->text[k]);
  }
  return 1;
}
static ApWord searchOffset(const SearchPattern *pattern,const unsigned char *p,ApWord size) {
  ApWord k=0;
  for (ApWord pos=0;pos<size;) {
    ApWord c=searchLetter(p,size,&pos);
    while (k && c!=pattern->text[k]) k=pattern->failure[k-1];
    if (c==pattern->text[k] && ++k==pattern->count) return pos-pattern->bytes;
  }
  return ~0u;
}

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
