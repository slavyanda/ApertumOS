// An opt-in request/reply endpoint for talk. No access to files, directory,
// process table, network or keyboard events directed at other applications.
#include "app.h"
#include "channel_text.h"
typedef struct {
  ApView screen;
  ApWord token,sent,bad,length;
  unsigned char reply[APC_LINE_BYTES+1];
} Service;
__attribute__((section(".entry")))
void start(ApCall *q,Service *s) {
  for (;;) {
    ApWord ok=call(q,AP_CHANNEL_INFO,0,0,0)==AP_OK;
    ApWord token=ok?q->arg[0]:0,peer=ok?q->arg[1]:0;
    ApWord count=ok?q->arg[2]:0,space=ok?q->arg[3]:0;
    if (s->token!=token) {
      zero(s,sizeof *s);
      s->token=token;
    }
    while (space && (count || s->length)) {
      if (!s->length) {
        if (call(q,AP_CHANNEL_READ,0,token,0)!=AP_OK) break;
        --count;
        if (q->arg[1]!=peer || !packetLine(q->data,q->bytes)) { ++s->bad; continue; }
        moveBytes(s->reply,q->data,q->bytes);
        s->length=q->bytes;
        packetUpper(s->reply,s->length);
        s->reply[s->length]=0;
      }
      moveBytes(q->data,s->reply,s->length);
      if (call(q,AP_CHANNEL_SEND,s->length,token,0)!=AP_OK) break;
      s->length=0;
      --space;
      ++s->sent;
    }
    ApView *v=&s->screen;
    zero(v,sizeof *v);
    add(line(v,0,AP_COLOR_ACCENT),"Upper    /    APM1");
    if (ok) {
      ApRow *r=line(v,2,AP_COLOR_TEXT);
      add(r,"Peer PID "); number(r,peer);
      r=line(v,4,AP_COLOR_TEXT);
      add(r,"Replies "); number(r,s->sent);
      r=line(v,5,AP_COLOR_TEXT);
      add(r,"Rejected "); number(r,s->bad);
      if (s->sent) add(line(v,7,AP_COLOR_TEXT),(const char *)s->reply);
    } else add(line(v,2,AP_COLOR_TEXT),"Waiting for link PID1 PID2");
    add(line(v,11,AP_COLOR_DIM),"Send one English or Russian line through talk.");
    show(q,v);
    waitFor(q,0);
  }
}
