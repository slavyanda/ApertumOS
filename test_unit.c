#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int U;
typedef unsigned char B;
typedef unsigned long long L;
enum { UNIT_LIMIT=4,NATIVE_SLOTS=12 };
typedef struct { char name[24]; U revision; B digest[32]; } UnitGrant;
#include "unit_core.h"

static void greeting(Unit *u) {
  ApService ready={.version=ASU_VERSION,.op=ASU_READY};
  u->state=UN_START;
  U wake=1;
  for (int j=0;j<8;j++) {
    ApService malformed=ready;
    ((B *)&malformed)[4*j]^=0x40;
    assert(!unitAccept(u,&malformed,&wake));
    assert(wake==UNIT_CLIENTS && u->state==UN_START);
  }
  assert(unitAccept(u,&ready,&wake) && wake==UNIT_CLIENTS && u->state==UN_READY);
  assert(!unitAccept(u,&ready,&wake));
}

int main(void) {
  Unit *u=units,*other=units+1;
  u->uid=4;
  u->pid=0x30000000;
  *other=*u;
  other->pid++;
  greeting(u);
  greeting(other);
  ApService frame;
  assert(!unitDeliver(u,&frame));
  unitSerial=~0u-2;
  for (U j=0;j<UNIT_CLIENTS;j++) {
    UnitClient *c=unitClients+j;
    assert(unitSubmit(c,0,0)==AP_STALE);
    unitAttach(c,u,100+j);
    assert(c->token && c->state==UC_BOUND);
    B data[AP_TEXT];
    memset(data,j,sizeof data);
    assert(unitSubmit(c,data,AP_TEXT+1)==AP_BAD);
    assert(unitSubmit(c,data,AP_TEXT)==AP_OK && c->serial && c->state==UC_PENDING);
    assert(unitSubmit(c,data,0)==AP_BUSY);
  }
  // With every sender continuously backlogged no slot can starve.
  for (U j=0;j<32000;j++) {
    U n=j%UNIT_CLIENTS;
    UnitClient *c=unitClients+n;
    assert(!unitDeliver(other,&frame));
    assert(unitDeliver(u,&frame) && !unitDeliver(u,&frame));
    assert(frame.version==ASU_VERSION && frame.op==ASU_REQUEST && frame.uid==4);
    assert(frame.client==100+n && frame.serial==c->serial && c->state==UC_ACTIVE);
    assert(frame.worker==u->pid && frame.bytes==AP_TEXT && !frame.status);
    for (U k=0;k<AP_TEXT;k++) assert(frame.data[k]==(B)n && !c->data[k]);
    frame.op=ASU_REPLY;
    U wake=0;
    for (int k=0;k<8;k++) {
      ApService malformed=frame;
      ((B *)&malformed)[k*4+3]^=0x80;
      assert(!unitAccept(u,&malformed,&wake) && wake==UNIT_CLIENTS);
      assert(c->state==UC_ACTIVE && u->state==UN_BUSY);
    }
    assert(unitAccept(u,&frame,&wake) && wake==n && c->state==UC_RESULT);
    assert(!unitAccept(u,&frame,&wake));
    assert(!memcmp(frame.data,c->data,AP_TEXT));
    assert(unitSubmit(c,0,0)==AP_BUSY);
    unitConsume(c);
    assert(!c->bytes && !c->serial && c->state==UC_BOUND);
    assert(unitSubmit(c,frame.data,AP_TEXT)==AP_OK);
  }
  assert(u->served==32000 && u->received==32000);
  assert(unitDeliver(u,&frame));
  UnitClient *c=&unitClients[u->active];
  U old=c->token,peer=c->pid,wake;
  unitClear(c);
  assert(!c->pid && !c->worker && !c->token && c->state==UC_FREE);
  // A reused PID on the very same service is still a new binding.
  unitAttach(c,u,peer);
  assert(c->token!=old && unitSubmit(c,(B *)"new",3)==AP_OK);
  frame.op=ASU_REPLY;
  assert(unitAccept(u,&frame,&wake) && wake==UNIT_CLIENTS);
  assert(c->state==UC_PENDING && c->bytes==3 && !memcmp(c->data,"new",3));
  c->uid++;
  for (U j=1;j<UNIT_CLIENTS;j++) unitClear(unitClients+j);
  assert(!unitDeliver(u,&frame));
  c->uid--;
  assert(unitDeliver(u,&frame) && frame.bytes==3);
  for (U j=3;j<AP_TEXT;j++) assert(!frame.data[j]);
  frame.op=ASU_REPLY;
  frame.status=ASU_INVALID;
  frame.bytes=0;
  assert(unitAccept(u,&frame,&wake) && !wake && c->status==ASU_INVALID);
  unitConsume(c);
  unitBackoff(u,UF_FAULT,100);
  assert(u->streak==1 && u->state==UN_BACKOFF && u->due==125);
  greeting(u);
  assert(u->streak==1);
  unitBackoff(u,UF_TIMEOUT,125);
  assert(u->streak==2 && u->state==UN_BACKOFF && u->due==175);
  unitBackoff(u,UF_PROTOCOL,175);
  assert(u->streak==3 && u->state==UN_BACKOFF && u->due==275);
  unitBackoff(u,UF_EXIT,275);
  assert(u->streak==4 && u->state==UN_FAILED && u->failures==4 && u->fault==UF_EXIT);
  puts("PASS ASU1 32000 requests, fairness, 256000 corrupt replies, stale bindings and bounded restart");
}
