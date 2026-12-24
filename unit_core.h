#ifndef APERTUM_UNIT_CORE
#define APERTUM_UNIT_CORE
#include "native/unit.h"
// Each bound client owns precisely one request or result. The application
// can only address this inbox. A new binding invalidates any late answer.
enum { UNIT_CLIENTS=UNIT_LIMIT+NATIVE_SLOTS, UNIT_RETRIES=3, UNIT_QUANTA=16 };
enum { UN_STOP, UN_START, UN_READY, UN_BUSY, UN_BACKOFF, UN_FAILED, UN_STALE };
enum { UC_FREE, UC_BOUND, UC_PENDING, UC_ACTIVE, UC_RESULT };
enum { UF_NONE, UF_MEMORY, UF_FAULT, UF_PROTOCOL, UF_TIMEOUT, UF_CHANGED, UF_EXIT };
typedef struct {
  U state,uid,pid,worker,token,serial,bytes,status;
  B data[AP_TEXT];
} UnitClient;
typedef struct {
  UnitGrant grant;
  U state,uid,pid,failures,streak,fault,starts,received,served,quanta;
  U nextClient,active,serial,token,peer;
  L due;
} Unit;
static UnitClient unitClients[UNIT_CLIENTS];
static Unit units[UNIT_LIMIT];
static U unitSerial;
static U unitTicket(void) {
  if (!++unitSerial) ++unitSerial;
  return unitSerial;
}
static void unitClear(UnitClient *c) { memset(c,0,sizeof *c); }
static void unitAttach(UnitClient *c,const Unit *u,U pid) {
  unitClear(c);
  c->state=UC_BOUND;
  c->uid=u->uid;
  c->worker=u->pid;
  c->pid=pid;
  c->token=unitTicket();
}
static U unitSubmit(UnitClient *c,const B *data,U n) {
  if (!c->token) return AP_STALE;
  if (c->state!=UC_BOUND) return AP_BUSY;
  if (n>AP_TEXT) return AP_BAD;
  c->serial=unitTicket();
  c->bytes=n;
  if (n) memcpy(c->data,data,n);
  c->state=UC_PENDING;
  return AP_OK;
}
static void unitConsume(UnitClient *c) {
  memset(c->data,0,sizeof c->data);
  c->bytes=c->status=c->serial=0;
  c->state=UC_BOUND;
}
static int unitDeliver(Unit *u,ApService *s) {
  if (u->state!=UN_READY || !u->pid) return 0;
  for (U j=0;j<UNIT_CLIENTS;j++) {
    U n=(u->nextClient+j)%UNIT_CLIENTS;
    UnitClient *c=&unitClients[n];
    if (c->state!=UC_PENDING || c->uid!=u->uid || c->worker!=u->pid) continue;
    u->active=n;
    u->nextClient=(n+1)%UNIT_CLIENTS;
    u->serial=c->serial;
    u->peer=c->pid;
    u->token=c->token;
    u->state=UN_BUSY;
    u->received++;
    u->quanta=0;
    c->state=UC_ACTIVE;
    *s=(ApService){.version=ASU_VERSION,.op=ASU_REQUEST,.serial=c->serial,.worker=u->pid,
                   .uid=c->uid,.client=c->pid,.bytes=c->bytes};
    memcpy(s->data,c->data,c->bytes);
    memset(c->data,0,sizeof c->data);
    c->bytes=0;
    return 1;
  }
  return 0;
}
// Validate the complete return header against the kernel's outstanding
// request before copying any reply. A closed receiver is a valid race.
static int unitAccept(Unit *u,const ApService *s,U *wake) {
  *wake=UNIT_CLIENTS;
  if (s->version!=ASU_VERSION) return 0;
  if (u->state==UN_START) {
    if (s->op!=ASU_READY || s->serial || s->worker || s->uid ||
        s->client || s->status || s->bytes) return 0;
  } else {
    if (u->state!=UN_BUSY || s->op!=ASU_REPLY || s->serial!=u->serial ||
        s->worker!=u->pid || s->client!=u->peer || s->uid!=u->uid ||
        s->status>ASU_REJECTED || s->bytes>AP_TEXT) return 0;
    UnitClient *c=&unitClients[u->active];
    if (c->state==UC_ACTIVE && c->token==u->token && c->serial==u->serial &&
        c->worker==u->pid && c->pid==u->peer && c->uid==u->uid) {
      c->bytes=s->bytes;
      c->status=s->status;
      memcpy(c->data,s->data,c->bytes);
      c->state=UC_RESULT;
      *wake=u->active;
    }
    u->served++;
    u->streak=0;
  }
  u->state=UN_READY;
  u->active=u->serial=u->token=u->peer=u->quanta=0;
  return 1;
}
static void unitBackoff(Unit *u,U cause,L now) {
  u->failures++;
  u->fault=cause;
  if (++u->streak>UNIT_RETRIES) u->state=UN_FAILED;
  else {
    u->state=UN_BACKOFF;
    u->due=now+(25u<<(u->streak-1));
  }
}
#endif
