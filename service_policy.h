#ifndef APERTUM_SERVICE_POLICY
#define APERTUM_SERVICE_POLICY
// ASB1 fixes the first eight bit numbers across releases. A set bit means
// manual startup. Runtime start/stop and dependency resolution stay in ASC1.
enum { ASB_TAG=0x31425341, ASB_MASK=255 };
typedef struct { U tag,revision,manual,complement; } ServicePolicy;
_Static_assert(sizeof(ServicePolicy)==16,"ASB1 layout");
static char *svcPolicyName="@services";
static U svcManual,svcRevision;
static int svcInvalid;
static void svcMountPolicy(void) {
  svcManual=svcRevision=svcInvalid=0;
  int i=idByName(APPS,svcPolicyName);
  if (i<0) return;
  ServicePolicy p={0};
  if (nodes[i].type==APP && nodes[i].size==sizeof p &&
      (!profiled() || !ownerOf(&fs.profiles,i))) memcpy(&p,files[i],sizeof p);
  if (p.tag!=ASB_TAG || !p.revision || p.manual>ASB_MASK || p.manual!=~p.complement) {
    // An ambiguous boot policy may not silently turn networking on.
    svcManual=ASB_MASK;
    svcInvalid=1;
    return;
  }
  svcManual=p.manual;
  svcRevision=p.revision;
}
static int svcPersist(U manual) {
  if (currentUid || !mounted || ioError || manual>ASB_MASK || svcRevision==~0u) return 0;
  if (!svcInvalid && manual==svcManual) return 1;
  ServicePolicy p={ASB_TAG,svcRevision+1,manual,~manual};
  if (!apsCommit(svcPolicyName,(B *)&p,sizeof p)) return 0;
  svcManual=manual;
  svcRevision=p.revision;
  svcInvalid=0;
  // A second data copy also protects against a torn sector in either bank.
  return apsCommit(svcPolicyName,(B *)&p,sizeof p)?1:2;
}
#endif
