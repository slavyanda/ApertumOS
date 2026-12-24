#include "share_store.h"
#include "service_policy.h"
#include "unit_policy.h"
static void testUnitGrant(Drive *d) {
  UnitGrant g={0},changed={0};
  UnitPolicy p,loaded;
  assert(currentUid==0 && !unitSigned("units",&g));
  int first=importTest("host.apx"),next=importTest("host2.apx");
  int client=importTest("client.apx");
  assert(apsInstall(first) && apsInstall(client));
  assert(!unitSigned("client",&g) && unitSigned("headless",&g));
  assert(g.revision==3 && !strcmp(g.name,"headless"));
  assert(unitPolicyRead(&p) && !p.generation);
  p.allowed[0]=g;
  assert(unitPolicyWrite(&p) && p.generation==1);
  int slot=idByName(APPS,unitKey);
  assert(slot>0 && !listed(slot) && !apsLaunch(slot));
  assert(unitPolicyRead(&loaded) && !memcmp(&loaded,&p,sizeof p));
  for (U j=0;j<sizeof p;j++) {
    if (j>=8 && j<12) continue;
    files[slot][j]^=0x40;
    assert(!unitPolicyRead(&loaded) && !loaded.generation);
    files[slot][j]^=0x40;
  }
  assert(unitPolicyRead(&loaded));
  loaded.allowed[2]=g;
  assert(!unitPolicyWrite(&loaded));
  loaded.allowed[2].name[0]='@';
  assert(!unitPolicyWrite(&loaded));
  loaded.allowed[2].name[0]='a';
  loaded.allowed[2].name[10]=1;
  assert(!unitPolicyWrite(&loaded));
  assert(apsInstall(next) && unitSigned("headless",&changed));
  assert(changed.revision==4 && memcmp(changed.digest,g.digest,32));
  assert(selectProfile(1) && unitPolicyRead(&loaded) && !loaded.generation &&
         !unitSigned("headless",&changed) && !unitPolicyWrite(&p));
  assert(selectProfile(0) && unitPolicyRead(&p) && p.generation==1);
  for (U j=1;j<=4;j++) {
    loaded=p;
    loaded.allowed[0]=changed;
    writes=0;failWrite=j;
    assert(!unitPolicyWrite(&loaded) && ioError && writes==j);
    failWrite=0;
    restart(d);
    apsMount();
    assert(mounted && selectProfile(0) && unitPolicyRead(&loaded));
    assert(!memcmp(&p,&loaded,sizeof p));
  }
  assert(unitSigned("headless",&changed) && changed.revision==4);
  p.allowed[0]=changed;
  assert(unitPolicyWrite(&p));
  assert(unitPolicyRead(&loaded) && loaded.generation==2 && !memcmp(&loaded,&p,sizeof p));
  puts("PASS AUP1 exact signed version, UID, duplicate names, 252 mutations and 4 torn writes");
}

static void testManualStart(Drive *d) {
  svcMountPolicy();
  assert(!svcInvalid && !svcManual && !svcRevision && !svcPersist(256));
  assert(svcPersist(0x41)==1 && svcRevision==1 && svcManual==0x41);
  int i=idByName(APPS,svcPolicyName);
  assert(i>0 && !listed(i) && !apsLaunch(i));
  for (int j=0;j<2;j++) {
    assert(readIndex(j)==1);
    ServicePolicy *p=(ServicePolicy *)files[i];
    assert(p->manual==0x41 && p->revision==1);
  }
  assert(selectProfile(1) && !svcPersist(0) && !nodes[i].type);
  assert(selectProfile(0));
  for (U fault=1;fault<=8;fault++) {
    U before=svcRevision;
    writes=0;failWrite=fault;
    U want=svcManual^8, old=svcManual;
    assert(svcPersist(want)==(fault<5?0:2) && ioError && writes==fault);
    failWrite=0;
    restart(d);
    svcMountPolicy();
    apsMount();
    assert(mounted && !svcInvalid && svcRevision==before+(fault>4));
    assert(svcManual==(fault<5?old:want) && selectProfile(0));
  }
  assert(svcPersist(0x40)==1);
  L newest=a4Last[i].first;
  address(newest,1)[9]^=1;
  restart(d);
  svcMountPolicy();
  apsMount();
  assert(recovered && !svcInvalid && svcManual==0x40 && a4Last[i].first!=newest);
  assert(selectProfile(0));
  for (U j=0;j<sizeof(ServicePolicy);j++) {
    if (j>=4 && j<8) continue; // revision is covered by the AFS CRC
    files[i][j]^=1;
    svcMountPolicy();
    assert(svcInvalid && svcManual==ASB_MASK);
    files[i][j]^=1;
  }
  assert(svcPersist(0)==1 && !svcInvalid && !svcManual);
  puts("PASS durable ASB1, restricted records, 8 torn writes, independent copies and recovery");
}
static void testShares(Drive *d,int package,int bad,int installed) {
  assert(!shareSend(1,package,"units.apx"));
  fs.profiles.tag=PROFILE_TAG;
  strcpy(fs.profiles.user[0].name,"alice");
  assert(syncVolume());
  for (int u=1;u<4;u++) {
    int i=1;
    while (i<INBOX && (nodes[i].type || privateSlot(i))) ++i;
    assert(i<INBOX);
    fs.profiles.home[u-1]=(Home){.note=i};
    strcpy(fs.profiles.user[u].name,u==1?"bob":u==2?"carol":"dave");
    assert(syncVolume());
  }
  assert(selectProfile(0));
  assert(!shareSend(0,0,"self") && !shareSend(-1,0,"bad"));
  assert(!shareSend(1,bad,"bad.apx") && !shareSend(1,installed,"bin"));
  assert(!shareSend(1,0,"../path") && !shareSend(1,0,"@native"));
  assert(shareSend(1,package,"units.apx") && !shareSend(1,package,"units.apx"));
  change("a private memo");
  assert(syncVolume());
  for (U fault=1;fault<=4;fault++) {
    writes=0;failWrite=fault;
    assert(!shareSend(1,0,"memo") && ioError && writes==fault);
    failWrite=0;
    restart(d);
    apsMount();
    assert(mounted && selectProfile(1) && !shareGet(0,"memo","leak"));
    assert(selectProfile(0));
  }
  assert(shareSend(1,0,"memo"));
  int i=idByName(APPS,"@share-1-memo");
  assert(i>0 && !listed(i) && shareTarget(nodes+i)==1);
  change("later private changes");
  assert(syncVolume() && selectProfile(2));
  assert(!shareGet(0,"memo","no") && !shareGet(0,"units.apx","no"));
  assert(!shareRevoke(1,"memo") && !shareGet(1,"memo","no"));
  assert(selectProfile(1) && !nodes[i].type && !files[i][0]);
  assert(!shareGet(0,"memo","../x") && !shareGet(1,"memo","self"));
  corruptRead=a4Last[i].first;
  assert(!shareGet(0,"memo","note"));
  corruptRead=~0ULL;
  for (U fault=1;fault<=4;fault++) {
    writes=0;failWrite=fault;
    assert(!shareGet(0,"memo","note") && ioError && writes==fault);
    failWrite=0;
    restart(d);
    apsMount();
    assert(mounted && selectProfile(1) && idByName(INBOX,"note")==-1);
  }
  assert(shareGet(0,"memo","note") && !shareGet(0,"memo","note"));
  int note=idByName(INBOX,"note");
  assert(note>0 && eq(files[note],"a private memo") && ownerOf(&lastFs.profiles,note)==1);
  assert(shareGet(0,"units.apx","units.apx"));
  int received=idByName(INBOX,"units.apx");
  assert(received>0 && apsInstall(received) && apsLaunch(idByName(APPS,"units")));
  assert(!shareSend(2,received,"unapproved") && shareSend(2,note,"copy"));
  assert(selectProfile(0));
  assert(shareRevoke(1,"memo") && !shareRevoke(1,"memo"));
  assert(selectProfile(1) && !shareGet(0,"memo","gone") && eq(files[note],"a private memo"));
  assert(selectProfile(2) && shareGet(1,"copy","note"));
  assert(eq(files[idByName(INBOX,"note")],"a private memo"));
  for (U j=0;j<CAP;j++) assert(!shareRecord[j]);
  assert(selectProfile(0));
  puts("PASS ASR1 recipient, no overwrite, send and revoke, signed install, corruption and 8 torn commits");
}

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
  testShares(d,src,bad,id);
  testManualStart(d);
  testUnitGrant(d);
  files[idByName(APPS,apxName)][0]^=1;
  apsMount();
  assert(apxPolicy.mode==APS_INVALID && !apsLaunch(id) && apsLaunch(app));
  puts("PASS APX1 native pin, revocation, rejection of new rights, rollback and independent A1 policy");
}
