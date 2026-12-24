// Included by test_afs4.c to use its real AFS4 formatter, restart and
// simulated write faults. test_aps.py supplies fresh, ephemeral signatures.
#include "bsd_lib.h"
#include "a1_engine.h"
#include "a1_verify.h"
static void logCount(char *label,int count) {
  snprintf(result,sizeof result,"%s%d",label,count);
}
#include "aps_policy.h"
static int importTest(char *path) {
  FILE *f=fopen(path,"rb");
  assert(f);
  int id=create(INBOX,path,PKG);
  assert(id>0);
  U n=fread(files[id],1,CAP,f);
  assert(n && n<CAP && feof(f));
  fclose(f);
  nodes[id].size=n;
  assert(syncVolume());
  return id;
}
static U activeRevision(int id) {
  ApsRecord r,a;
  assert(apsFile(id,&r,&a) && apsLaunch(id));
  return r.revision;
}
#ifdef APERTUM_APX_TEST
#include "test_apx_driver.h"
#endif
static int testAps(Drive *d) {
  int first=importTest("one.aps"),second=importTest("two.aps"),third=importTest("three.aps");
  int wrong=importTest("other.aps"),plain=importTest("plain.ospkg"),bad=importTest("bad.aps");
  FILE *f=fopen("pin","r");
  char key[70];
  assert(f && fgets(key,sizeof key,f));
  fclose(f);
  U size=nodes[first].size;
  B *bytes=(B *)files[first],pin[32];
  assert(apsHex(key,pin) && !apsHex("deadbeef",pin));
  ApsRecord r;
  apxStatus();
  assert(apsImport(bytes,size,0) && !apsImport(bytes,size,1));
  assert(apsRead(bytes,size,&r) && r.payload<size && r.revision==11);
  for (U j=0;j<size;j++)
    if (j!=r.payload) assert(!apsRead(bytes,j,&r));
  assert(apsRead(bytes,size,&r) && apsSignature(r,pin));
  assert(!apsInstall(first) && !apsSetPolicy(bad,key,0) && !apsSetPolicy(wrong,key,0));
  assert(apsInstall(plain));
  int id=idByName(APPS,"counter");
  assert(id>0 && apsLaunch(id));
  currentUid=1;
  assert(!apsSetPolicy(first,key,0));
  currentUid=0;
  assert(apsSetPolicy(first,key,0));
  restart(d);
  apsMount();
  assert(apsPolicy.mode==APS_PINNED && !apsLaunch(id) && !apsInstall(plain));
  apsStatus();
  apsVerify(bad);
  assert(eq(result,"Invalid signature") && !apsInstall(bad));
  assert(!apsInstall(wrong) && apsInstall(first) && !apsInstall(first));
  assert(activeRevision(id)==11 && !apsSwitch(id,0));
  // One failure at each write in a package replacement. The AFS map, inode
  // table and header are committed only after the combined body.
  for (U mode=0;mode<2;mode++) {
    U before=generation,expected=mode?12:11;
    for (U fault=1;fault<=4;fault++) {
      writes=0;failWrite=fault;
      assert(!(mode?apsSwitch(id,0):apsInstall(second)) && ioError && writes==fault);
      assert(activeRevision(id)==expected);
      failWrite=0;
      restart(d);
      apsMount();
      assert(mounted && generation==before && activeRevision(id)==expected);
    }
    if (!mode) assert(apsInstall(second) && activeRevision(id)==12);
    else assert(apsSwitch(id,0) && activeRevision(id)==11);
    restart(d);
    apsMount();
  }
  assert(!apsInstall(second) && !apsInstall(first) && !apsInstall(plain));
  assert(!apsSwitch(id,0) && apsSwitch(id,1) && activeRevision(id)==12);
  assert(!apsSwitch(id,1) && apsInstall(third) && activeRevision(id)==13);
  apsVerify(id);
  assert(eq(result,"APS1 signature and publisher OK"));
  files[id][nodes[id].size-1]^=1;
  assert(!apsSwitch(id,0));
  apsVerify(id);
  assert(eq(result,"Invalid alternate signature"));
  files[id][nodes[id].size-1]^=1;
  assert(apsRead((B *)files[id],nodes[id].size,&r));
  files[id][r.length-1]^=1;
  assert(!apsLaunch(id) && !apsSwitch(id,0));
  files[id][r.length-1]^=1;
  assert(apsLaunch(id) && apsSetPolicy(-1,key,1));
  restart(d);
  apsMount();
  assert(apsPolicy.mode==APS_REVOKED && !apsLaunch(id) && !apsInstall(plain));
  assert(apsSetPolicy(first,key,0) && apsLaunch(id));
#ifdef APERTUM_APX_TEST
  testApx(d,key,first,id);
#endif
  files[idByName(APPS,apsName)][0]^=1;
  apsMount();
  assert(apsPolicy.mode==APS_INVALID && !apsLaunch(id) && !apsInstall(plain));
  puts("PASS APS1 cross-check, permissions, rollback, restore, revoke, corrupt packets and 8 torn commits");
  return 0;
}
