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
