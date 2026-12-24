#include "apx_state.h"

static void testState(Drive *d,int id) {
  Package app;
  memcpy(&app,files[id],sizeof app);
  B pin[32];
  memcpy(pin,apxPolicy.pin,sizeof pin);
  ApCall q={.op=AP_STATE_LOAD};
  assert(stateCall(&app,pin,&q,1)==AP_OK && !q.bytes && !q.arg[0]);
  q.bytes=1;
  assert(stateCall(&app,pin,&q,1)==AP_BAD);
  q.op=AP_STATE_SAVE;
  q.bytes=AP_TEXT+1;
  assert(stateCall(&app,pin,&q,1)==AP_BAD);
  q.bytes=AP_TEXT;
  for (U j=0;j<AP_TEXT;j++) q.data[j]=(B)(j*31);
  assert(stateCall(&app,pin,&q,1)==AP_OK && q.arg[0]==1 && !q.bytes);
  q.bytes=1;
  assert(stateCall(&app,pin,&q,2)==AP_BUSY && q.arg[0]==1 && !q.bytes);
  q.arg[0]=0;
  assert(stateCall(&app,pin,&q,100)==AP_STALE && q.arg[0]==1);
  q=(ApCall){.op=AP_STATE_LOAD};
  assert(stateCall(&app,pin,&q,200)==AP_OK && q.arg[0]==1 && q.bytes==AP_TEXT);
  for (U j=0;j<AP_TEXT;j++) assert(q.data[j]==(B)(j*31));
  char name[AKV_PATH];
  stateName(name,pin,app.id);
  int inode=idByName(APPS,name);
  assert(inode>0 && !listed(inode) && !apsLaunch(inode));
  // Even a synthetic transplant cannot open another authenticated record.
  currentUid=1;
  q=(ApCall){.op=AP_STATE_LOAD};
  assert(stateCall(&app,pin,&q,205)==AP_IO);
  currentUid=0;
  app.rights|=AP_RIGHT_IPC;
  assert(stateCall(&app,pin,&q,210)==AP_DENIED);
  app.rights^=AP_RIGHT_IPC;
  pin[15]^=1;
  assert(stateCall(&app,pin,&q,210)==AP_DENIED);
  pin[15]^=1;
  app.id[0]^=1;
  assert(stateCall(&app,pin,&q,210)==AP_OK && !q.bytes && !q.arg[0]);
  app.id[0]^=1;
  for (U i=0;i<sizeof(AkvHeader)+AP_TEXT;i++) {
    files[inode][i]^=1;
    q=(ApCall){.op=AP_STATE_LOAD};
    U result=stateCall(&app,pin,&q,211);
    // Generation is validated by AFS against the entire file CRC.
    if (i>=8 && i<12) assert(result==AP_IO || (result==AP_OK && q.arg[0]!=1));
    else assert(result==AP_IO);
    files[inode][i]^=1;
  }
  U before=generation;
  for (U fault=1;fault<=4;fault++) {
    writes=0;failWrite=fault;
    q=(ApCall){.op=AP_STATE_SAVE,.arg={1},.bytes=13};
    memset(q.data,'r',13);
    assert(stateCall(&app,pin,&q,300+10*fault)==AP_IO && ioError && writes==fault);
    failWrite=0;
    restart(d);
    apsMount();
    assert(mounted && generation==before && apsLaunch(id));
    q=(ApCall){.op=AP_STATE_LOAD};
    assert(stateCall(&app,pin,&q,400)==AP_OK && q.arg[0]==1 && q.bytes==AP_TEXT);
    for (U j=0;j<AP_TEXT;j++) assert(q.data[j]==(B)(j*31));
  }
  q=(ApCall){.op=AP_STATE_SAVE,.arg={1}};
  assert(stateCall(&app,pin,&q,500)==AP_OK && q.arg[0]==2);
  restart(d);
  apsMount();
  q=(ApCall){.op=AP_STATE_LOAD};
  assert(stateCall(&app,pin,&q,600)==AP_OK && !q.bytes && q.arg[0]==2);
  q=(ApCall){.op=AP_STATE_SAVE,.arg={1}};
  assert(stateCall(&app,pin,&q,601)==AP_STALE && q.arg[0]==2);
  puts("PASS AKV1 application storage, independent UID, ID, publisher, quota, CAS, 4064 mutations and 4 torn commits");
}

// Included after the A1 test pins the same publisher. Trust in that key
// must not cross from one execution format to the other.
static void testApx(Drive *d,char *key,int a1,int app) {
  int src=importTest("units.apx"),next=importTest("next.apx"),extra=importTest("extra.apx");
  int wrong=importTest("other.apx"),bad=importTest("bad.apx"),share=importTest("share.apx");
  int clash=importTest("clash.apx");
  B *bytes=(B *)files[src];
  U n=nodes[src].size;
  ApsRecord r;
  assert(apsRead(bytes,n,&r) && r.revision==1);
  assert(apsImport(bytes,n,1) && !apsImport(bytes,n,0));
  for (U j=0;j<n;j++) assert(!apsRead(bytes,j,&r));
  // A correct CRC cannot confer rights, authorize a different ABI, or
  // make an inconsistent image loadable.
  U offsets[]={0,4,8,12,16,20,24,28,32,55,79,103,119,191,192,255,256,260,264,268};
  U crc=((Package *)bytes)->crc, payload=((Package *)bytes)->size;
  for (U j=0;j<sizeof offsets/sizeof offsets[0];j++) {
    U at=offsets[j];
    bytes[at]^=0x80;
    if (at!=8) {
      ((Package *)bytes)->crc=0;
      ((Package *)bytes)->crc=checksum(bytes,payload);
    }
    assert(!apsRead(bytes,n,&r));
    bytes[at]^=0x80;
    ((Package *)bytes)->crc=crc;
    assert(apsRead(bytes,n,&r));
  }
  assert(apsPolicy.mode==APS_PINNED && apxPolicy.mode==APS_OPEN);
  assert(!apsInstall(src) && !apsSetPublisher(a1,key,0,1));
  assert(!apsSetPublisher(bad,key,0,1) && !apsSetPublisher(wrong,key,0,1));
  currentUid=1;
  assert(!apsSetPublisher(src,key,0,1));
  currentUid=0;
  assert(apsSetPublisher(src,key,0,1));
  assert(!apsInstall(bad) && !apsInstall(wrong) && !apsInstall(clash));
  assert(apsInstall(src) && apsInstall(share));
  int data=importTest("data.apx");
  assert(apsInstall(data));
  int stateId=idByName(APPS,"persist");
  assert(stateId>0);
  testState(d,stateId);
  int id=idByName(APPS,"units");
  assert(id>0 && activeRevision(id)==1 && !apsInstall(src) && !apsInstall(extra));
  assert(apsInstall(next) && activeRevision(id)==2);
  assert(apsSwitch(id,0) && activeRevision(id)==1 && !apsInstall(next));
  assert(apsSwitch(id,1) && activeRevision(id)==2);
  restart(d);
  apsMount();
  assert(activeRevision(id)==2 && apsLaunch(app) && apxPolicy.mode==APS_PINNED);
  apsVerify(id);
  assert(eq(result,"APX1 signature and publisher OK"));
  files[id][nodes[id].size-1]^=1;
  assert(!apsSwitch(id,0));
  files[id][nodes[id].size-1]^=1;
  assert(apsRead((B *)files[id],nodes[id].size,&r));
  files[id][r.length-1]^=1;
  assert(!apsLaunch(id) && !apsSwitch(id,0));
  files[id][r.length-1]^=1;
  currentUid=1;
  assert(!apsSetPublisher(-1,key,1,1));
  currentUid=0;
  assert(apsSetPublisher(-1,key,1,1) && !apsLaunch(id) && apsLaunch(app));
  restart(d);
  apsMount();
  assert(apxPolicy.mode==APS_REVOKED && apsLaunch(app) && !apsLaunch(id));
  assert(apsSetPublisher(src,key,0,1) && apsLaunch(id));
  files[idByName(APPS,apxName)][0]^=1;
  apsMount();
  assert(apxPolicy.mode==APS_INVALID && !apsLaunch(id) && apsLaunch(app));
  puts("PASS APX1 native pin, revocation, rejection of new rights, rollback and independent A1 policy");
}
