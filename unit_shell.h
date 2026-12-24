#ifndef APERTUM_UNIT_SHELL
#define APERTUM_UNIT_SHELL
static char *unitState[]={"stopped","starting","ready","busy","backoff","failed","changed"};
static char *unitFault[]={"none","resources","exception","protocol","timeout","approval needed","exit"};
static void unitShow(U j,int detail) {
  Unit *u=units+j;
  char row[88];
  if (detail) {
    a4Log("Service PID   ",u->pid);
    a4Log("Revision      ",u->grant.revision);
    a4Log("Starts        ",u->starts);
    a4Log("Handled       ",u->served);
    a4Log("Faults        ",u->failures);
    copy(row,"Last fault    ");
    copy(row+length(row),unitFault[u->fault]);
    logline(row);
  }
  copy(row,u->grant.name);
  copy(row+length(row),"  ");
  copy(row+length(row),unitState[u->state]);
  copy(row+length(row),unitPolicy.allowed[j].revision?"  automatic":"  manual");
  logline(row);
}
static void unitResult(U j) {
  UnitClient *c=unitClients+j;
  if (c->state!=UC_RESULT) {
    logline(c->state==UC_ACTIVE || c->state==UC_PENDING?"Request pending":"No reply");
    return;
  }
  if (c->status) logline(c->status==ASU_INVALID?"Invalid service input":"Request rejected");
  else if (!c->bytes) logline("Empty reply");
  else if (c->bytes>512 || !nativeText(c->data,c->bytes,0))
    a4Log("Non-text or long reply, bytes  ",c->bytes);
  else {
    char text[514];
    memcpy(text,c->data,c->bytes);
    text[c->bytes]=0;
    logline(text);
  }
  unitConsume(c);
}
static int unitCommand(char *input) {
  if (!eq(input,"unit") && !starts((B *)input,"unit ")) return 0;
  if (!unitEnabled()) { logline("User services unavailable");return 1; }
  char buffer[LINE];
  copy(buffer,input);
  char *t=buffer;
  word(&t);
  char *op=word(&t),*id=word(&t);
  int ok=unitMount();
  if (eq(op,"reset") && eq(id,"confirm") && !*t && unitOwner==currentUid && !lock) {
    UnitPolicy p={.tag=UNIT_TAG,.uid=currentUid,.generation=unitPolicy.generation};
    if (!unitPolicyWrite(&p)) logline("Cannot reset startup grants");
    else { unitForget();logline("User services cleared"); }
    return 1;
  }
  if (!ok) { logline("Invalid grants. Use unit reset confirm");return 1; }
  if ((!*op || eq(op,"list")) && !*id) {
    int any=0;
    for (U j=0;j<UNIT_LIMIT;j++) if (units[j].grant.revision) {
      any=1;
      unitShow(j,0);
    }
    if (!any) logline("No private services");
    return 1;
  }
  if ((eq(op,"call") || eq(op,"bind"))?(!*id || !*t):(*t || !*id)) {
    logline("Use unit OP NAME [DATA]");
    return 1;
  }
  int j=unitFind(id);
  int enable=eq(op,"enable");
  if (enable || (j<0 && eq(op,"start"))) {
    UnitGrant g;
    if (!unitSigned(id,&g)) { logline("Signed service required");return 1; }
    if (j<0) {
      for (j=0;j<UNIT_LIMIT && units[j].grant.revision;j++) {}
      if (j==UNIT_LIMIT) { logline("Service limit reached");return 1; }
    }
    if (enable) {
      UnitPolicy next=unitPolicy;
      next.allowed[j]=g;
      if (!unitPolicyWrite(&next)) { logline("Unable to save startup grant");return 1; }
      unitPolicy=next;
    }
    unitStop(j);
    units[j]=(Unit){.grant=g,.uid=currentUid};
    unitStart(j);
    logline(enable?"Startup approved for this exact version":"Service requested");
    return 1;
  }
  if (j<0) { logline("Unknown local service");return 1; }
  Unit *u=units+j;
  if (eq(op,"status")) unitShow(j,1);
  else if (eq(op,"disable")) {
    if (unitPolicy.allowed[j].revision) {
      UnitPolicy next=unitPolicy;
      next.allowed[j]=(UnitGrant){0};
      if (!unitPolicyWrite(&next)) { logline("Unable to remove startup grant");return 1; }
      unitPolicy=next;
    }
    unitStop(j);
    *u=(Unit){0};
    logline("Service disabled and stopped");
  } else if (eq(op,"stop")) {
    unitStop(j);
    logline("Service stopped");
  } else if (eq(op,"start") || eq(op,"restart")) {
    if (u->pid && eq(op,"start")) { logline("Already running");return 1; }
    unitStop(j);
    u->streak=0;
    unitStart(j);
    logline(u->state==UN_STALE?"New approval required":"Service requested");
  } else if (eq(op,"result")) unitResult(j);
  else if (eq(op,"bind")) {
    int pid=decimal(word(&t));
    logline(!*t && pid>0 && unitBind(j,pid)?"Client connected":"Need an unbound local client");
  } else if (eq(op,"call")) {
    UnitClient *c=unitClients+j;
    if (!u->pid) logline("Service unavailable");
    else {
      if (!c->token) unitAttach(c,u,0);
      U r=unitSubmit(c,(B *)t,length(t));
      logline(r==AP_OK?"Request queued":"Read the previous reply first");
    }
  } else logline("Use list status start stop restart enable disable bind call result");
  return 1;
}
#endif
