#ifndef APERTUM_UNIT_POLICY
#define APERTUM_UNIT_POLICY
// A per-profile allowlist with a hash of the exact signed envelope. Both
// the current machine publisher and this per-user grant must validate.
enum { UNIT_LIMIT=4, UNIT_TAG=0x31505541 }; // AUP1
typedef struct {
  char name[24];
  U revision;
  B digest[32];
} UnitGrant;
typedef struct {
  U tag,uid,generation,check;
  UnitGrant allowed[UNIT_LIMIT];
} UnitPolicy;
_Static_assert(sizeof(UnitGrant)==60 && sizeof(UnitPolicy)==256,"AUP1 local service grants");
static char *unitKey="@units";
static int unitNameOK(const char *id) {
  if (*id<'a' || *id>'z') return 0;
  U i=1;
  for (;i<24 && id[i];i++)
    if (!(id[i]>='a' && id[i]<='z') && !(id[i]>='0' && id[i]<='9') &&
        id[i]!='-' && id[i]!='_') return 0;
  if (i==24) return 0;
  for (;i<24;i++) if (id[i]) return 0;
  return 1;
}
static int unitPolicyValid(const UnitPolicy *p) {
  if (p->tag!=UNIT_TAG || p->uid!=(U)currentUid || !p->generation ||
      p->check!=checksum(p->allowed,sizeof p->allowed)) return 0;
  for (U j=0;j<UNIT_LIMIT;j++) {
    const UnitGrant *g=&p->allowed[j];
    if (!g->revision) {
      UnitGrant empty={0};
      if (memcmp(g,&empty,sizeof *g)) return 0;
      continue;
    }
    if (g->revision>2147483647u || !unitNameOK(g->name)) return 0;
    for (U k=0;k<j;k++) if (!memcmp(p->allowed[k].name,g->name,sizeof g->name)) return 0;
  }
  return 1;
}
static int unitPolicyRead(UnitPolicy *out) {
  *out=(UnitPolicy){.tag=UNIT_TAG,.uid=currentUid};
  if ((U)currentUid>=PROFILE_COUNT) return 0;
  int i=idByName(APPS,unitKey);
  if (i<0) return 1;
  UnitPolicy p;
  if (hidden(i) || nodes[i].type!=APP || nodes[i].size!=sizeof p) return 0;
  memcpy(&p,files[i],sizeof p);
  if (!unitPolicyValid(&p)) return 0;
  *out=p;
  return 1;
}
static int unitPolicyWrite(UnitPolicy *p) {
  if ((U)currentUid>=PROFILE_COUNT || p->generation==~0u || !mounted || ioError) return 0;
  p->generation++;
  p->check=checksum(p->allowed,sizeof p->allowed);
  if (!unitPolicyValid(p) || !apsCommit(unitKey,(const B *)p,sizeof *p)) return 0;
  return 1;
}
static const Package *unitSigned(char *name,UnitGrant *out) {
  ApsRecord r,other;
  int i=idByName(APPS,name);
  if (!apsFile(i,&r,&other) || nodes[i].type!=APP || !apxRecord(r.bytes) ||
      !apsAllowed(r)) return 0;
  const Package *p=(const Package *)r.bytes;
  if (p->rights!=AP_RIGHT_SERVICE) return 0;
  *out=(UnitGrant){.revision=r.revision};
  memcpy(out->name,p->id,sizeof out->name);
  br_sha256_context h;
  br_sha256_init(&h);
  br_sha256_update(&h,r.bytes,r.length);
  br_sha256_out(&h,out->digest);
  return p;
}
#endif
