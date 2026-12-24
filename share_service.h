#ifndef APERTUM_SHARE_SERVICE
#define APERTUM_SHARE_SERVICE
#include "share_store.h"
static int shareAnnounced=-1;
static int shareList(int outgoing,int print) {
  if (!profiled() || currentUid<0) return 0;
  U total=0;
  for (int i=1;i<INBOX;i++) {
    Node *node=&lastFs.node[i];
    int to=shareTarget(node),from=ownerOf(&lastFs.profiles,i);
    if (to<0 || (outgoing?from:to)!=currentUid) continue;
    int peer=outgoing?to:from;
    if (!sharePeer(peer)) continue;
    if (print) {
      char row[88];
      copy(row,fs.profiles.user[peer].name);
      copy(row+length(row),"  ");
      copy(row+length(row),node->name+9);
      logline(row);
    }
    total++;
  }
  return total;
}
static int svcShare(int phase) {
  if (phase==SVC_CLOSE) {
    shareAnnounced=-1;
    memset(shareRecord,0,sizeof shareRecord);
    return 0;
  }
  if (!mounted) return SVC_MISSING;
  if (phase==SVC_POLL && !lock && profiled() && currentUid>=0 && currentUid!=shareAnnounced) {
    shareAnnounced=currentUid;
    if (shareList(0,0)) {
      notify("Есть файлы для вас. F4   share list");
      return 1;
    }
  }
  return 0;
}
static int shareCommand(char *input) {
  if (!eq(input,"share") && !starts((B *)input,"share ")) return 0;
  if (!profiled()) { logline("Set administrator password with users init NAME"); return 1; }
  if (svcManager.entries[SVC_SHARE].info.state!=SVC_RUNNING) {
    logline("Sharing service unavailable");
    return 1;
  }
  char text[LINE];
  copy(text,input+5);
  char *t=text,*op=word(&t),*user=word(&t),*item=word(&t),*label=word(&t);
  if (!*t && *op && !*user && !*item && !*label && (eq(op,"list") || eq(op,"out"))) {
    if (!shareList(eq(op,"out"),1)) logline("No shared files");
    return 1;
  }
  if (*item && *user && !*t) {
    U peer=0;
    while (peer<PROFILE_COUNT && !eq(user,fs.profiles.user[peer].name)) peer++;
    if (eq(op,"send")) {
      int id=resolve(item);
      if (id<0) id=idByName(INBOX,item);
      if (!*label && (U)id<INBOX) label=nodes[id].name;
      logline(shareSend(peer,id,label)?"Copy offered":"Cannot share this file");
      return 1;
    }
    if (eq(op,"get")) {
      logline(shareGet(peer,item,*label?label:item)?"Saved in inbox":"Unavailable or name in use");
      return 1;
    }
    if (eq(op,"revoke") && !*label) {
      logline(shareRevoke(peer,item)?"Offer revoked":"No matching offer");
      return 1;
    }
  }
  logline("share list | share out | share send USER FILE [LABEL]");
  logline("share get FROM LABEL [AS] | share revoke USER LABEL");
  return 1;
}
#endif
