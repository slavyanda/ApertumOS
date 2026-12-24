#ifndef APERTUM_UNIT_MANAGER
#define APERTUM_UNIT_MANAGER
#include "unit_policy.h"
#include "unit_core.h"
_Static_assert(UNIT_LIMIT<=NATIVE_BATCH,"one ticket per worker");
static NativeTask unitTasks[UNIT_LIMIT];
static UnitPolicy unitPolicy;
static int unitOwner=-1,unitInvalid;
static U unitPid=0x30000000;
static L unitTotal,unitFaults;

static int unitEnabled(void) {
  return svcManager.entries[SVC_UNITS].info.state==SVC_RUNNING;
}
static U unitCount(void) {
  U n=0;
  if (currentUid>=0 && currentUid==unitOwner)
    for (U j=0;j<UNIT_LIMIT;j++) n+=units[j].pid!=0;
  return n;
}
static void unitDetach(int a) {
  if (a>=A1_END && a<APP_END) unitClear(&unitClients[UNIT_LIMIT+a-A1_END]);
}
static void unitWake(U n) {
  if (n<UNIT_LIMIT || n>=UNIT_CLIENTS || unitOwner!=currentUid) return;
  int a=A1_END+n-UNIT_LIMIT;
  NativePort *p=nativePorts+(a-A1_END);
  if (!win[a].active || !(p->caps&AP_RIGHT_CLIENT) || proc[a].pid!=unitClients[n].pid ||
      (U)currentUid!=p->uid || proc[a].halted) return;
  p->signal=1;
  if (p->pending) proc[a].wake=0;
}
static void unitStop(U index) {
  Unit *u=units+index;
  if (u->pid) for (U n=0;n<UNIT_CLIENTS;n++) if (unitClients[n].worker==u->pid) {
    unitWake(n);
    unitClear(unitClients+n);
  }
  nativeDrop(unitTasks+index);
  u->state=UN_STOP;
  u->pid=u->peer=u->token=u->serial=u->active=u->quanta=0;
}
static void unitForget(void) {
  for (U j=0;j<UNIT_LIMIT;j++) unitStop(j);
  unitOwner=-1;
  unitInvalid=0;
  memset(units,0,sizeof units);
  memset(unitClients,0,sizeof unitClients);
  memset(&unitPolicy,0,sizeof unitPolicy);
}
// Called after revocation, replacement and removal, before another
// instruction of affected code can run, including through a bound client.
static void unitChanged(char *id) {
  for (U j=0;j<UNIT_LIMIT;j++) {
    Unit *u=units+j;
    if (u->grant.revision && (!id || eq(u->grant.name,id))) {
      unitStop(j);
      u->state=UN_STALE;
      u->fault=UF_CHANGED;
    }
  }
}
static void unitFailure(U j,U cause) {
  unitStop(j);
  unitBackoff(units+j,cause,runtimeClock);
  ++unitFaults;
}
static U unitNewPid(void) {
  for (;;) {
    if (unitPid>=0x40000000u) unitPid=0x30000000u;
    U pid=unitPid++,j=0;
    while (j<UNIT_LIMIT && units[j].pid!=pid) j++;
    if (j==UNIT_LIMIT) return pid;
  }
}
static void unitStart(U j) {
  Unit *u=units+j;
  UnitGrant actual;
  const Package *p=unitSigned(u->grant.name,&actual);
  if (!p || memcmp(&u->grant,&actual,sizeof actual) || u->uid!=(U)currentUid) {
    u->state=UN_STALE;
    u->fault=UF_CHANGED;
    return;
  }
  if (!userReady() || !apDelay(1) ||
      !nativeStart(unitTasks+j,(NativeImage){(const B *)(p+1),p->count})) {
    unitFailure(j,UF_MEMORY);
    return;
  }
  u->pid=unitNewPid();
  u->starts++;
  u->state=UN_START;
  memset(unitTasks[j].space->data,0,sizeof(ApService));
}
static int unitMount(void) {
  if ((U)currentUid>=PROFILE_COUNT || lock || !unitEnabled()) return 0;
  if (unitOwner==currentUid) return !unitInvalid;
  unitForget();
  unitOwner=currentUid;
  if (!unitPolicyRead(&unitPolicy)) { unitInvalid=1;return 0; }
  for (U j=0;j<UNIT_LIMIT;j++) {
    UnitGrant *g=&unitPolicy.allowed[j];
    if (!g->revision) continue;
    units[j]=(Unit){.grant=*g,.uid=currentUid};
    unitStart(j);
  }
  return 1;
}
static int svcUnits(int phase) {
  if (phase==SVC_CLOSE) { unitForget();return 0; }
  if (phase==SVC_OPEN) return userReady()?0:SVC_MISSING;
  if (!unitMount()) return 0;
  U ready=0;
  for (U j=0;j<UNIT_LIMIT;j++) {
    Unit *u=units+j;
    if (u->state==UN_BACKOFF && runtimeClock>=u->due) unitStart(j);
    if (u->state==UN_READY)
      unitDeliver(u,(ApService *)unitTasks[j].space->data);
    if (u->state==UN_BUSY || u->state==UN_START) ready|=1u<<j;
  }
  if (!ready) return 0; // Zero guest instructions and no timer work while idle.
  int trap[UNIT_LIMIT];
  nativeRunGroup(unitTasks,ready,trap,1);
  for (U j=0;j<UNIT_LIMIT;j++) if (ready&(1u<<j)) {
    Unit *u=units+j;
    if (trap[j]==NATIVE_QUANTUM) {
      if (++u->quanta>=UNIT_QUANTA) unitFailure(j,UF_TIMEOUT);
      continue;
    }
    if (trap[j]!=NATIVE_CALL) {
      unitFailure(j,trap[j]?UF_FAULT:UF_EXIT);
      continue;
    }
    U wake,reply=u->state==UN_BUSY;
    ApService *s=(ApService *)unitTasks[j].space->data;
    if (!unitAccept(u,s,&wake)) { unitFailure(j,UF_PROTOCOL);continue; }
    memset(s,0,sizeof *s);
    unitTotal+=reply;
    unitWake(wake);
  }
  return 0;
}
static int unitFind(char *id) {
  if (*id) for (int j=0;j<UNIT_LIMIT;j++)
    if (units[j].grant.revision && eq(units[j].grant.name,id)) return j;
  return -1;
}
static int unitBind(U j,U pid) {
  const Unit *u=units+j;
  if (!pid || !u->pid || u->uid!=(U)currentUid || unitOwner!=currentUid) return 0;
  for (int a=A1_END;a<APP_END;a++) if (win[a].active && !proc[a].halted && proc[a].pid==pid) {
    NativePort *p=nativePorts+(a-A1_END);
    UnitClient *c=&unitClients[UNIT_LIMIT+a-A1_END];
    if (p->kind!=NATIVE_APX_CLIENT || p->uid!=u->uid || c->token ||
        p->caps!=nativeRights(p->kind)) return 0;
    unitAttach(c,u,pid);
    unitWake(UNIT_LIMIT+a-A1_END);
    return 1;
  }
  return 0;
}
static U unitClientCall(NativePort *p,Process *process,ApCall *q) {
  if (unitOwner!=currentUid || !unitEnabled() || lock || p->kind!=NATIVE_APX_CLIENT)
    return AP_DENIED;
  U slot=p-nativePorts;
  if (slot>=NATIVE_SLOTS || process!=proc+A1_END+slot || !process->pid) return AP_DENIED;
  UnitClient *c=&unitClients[UNIT_LIMIT+slot];
  U n=q->bytes,token=q->arg[0];
  q->bytes=q->arg[0]=0;
  if (!c->token || c->pid!=process->pid || c->uid!=p->uid) return AP_MISSING;
  if (q->op!=AP_UNIT_ASK && n) return AP_BAD;
  if (q->op==AP_UNIT_INFO) {
    if (token) return AP_BAD;
    for (U j=0;j<UNIT_LIMIT;j++) if (units[j].pid==c->worker) {
      q->arg[0]=c->token;
      q->arg[1]=c->worker;
      q->arg[2]=units[j].grant.revision;
      q->arg[3]=c->state==UC_RESULT;
      q->bytes=length(units[j].grant.name);
      memcpy(q->data,units[j].grant.name,q->bytes);
      return AP_OK;
    }
    return AP_STALE;
  }
  if (token!=c->token) return AP_STALE;
  if (q->op==AP_UNIT_ASK) return unitSubmit(c,q->data,n);
  if (q->op==AP_UNIT_CLOSE) { unitClear(c);return AP_OK; }
  if (q->op!=AP_UNIT_TAKE) return AP_BAD;
  if (c->state!=UC_RESULT) return AP_BUSY;
  q->bytes=c->bytes;
  q->arg[0]=c->serial;
  q->arg[1]=c->status;
  memcpy(q->data,c->data,q->bytes);
  unitConsume(c);
  return AP_OK;
}
#include "unit_shell.h"
#endif
