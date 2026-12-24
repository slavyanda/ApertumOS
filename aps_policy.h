#include "aps.h"
// A protected APP node (not a valid A1 identifier) stores the administrator's
// key fingerprint. It is read at mount before hiding other users' entries.
// A missing record keeps compatibility with the SDK's unsigned development
// mode. A revoked or malformed record grants no execution privileges.
enum { APS_OPEN, APS_PINNED, APS_REVOKED, APS_INVALID };
typedef struct { U tag,mode; B pin[32]; } ApsPolicy;
static ApsPolicy apsPolicy;
static char *apsName="@publisher";
static void apsMount(void) {
  apsPolicy=(ApsPolicy){0};
  int j=idByName(APPS,apsName);
  if (j<0) return;
  ApsPolicy p={0};
  if (nodes[j].type==APP && nodes[j].size==sizeof p &&
      (!profiled() || !ownerOf(&fs.profiles,j))) memcpy(&p,files[j],sizeof p);
  if (p.tag==0x31504b41 && (p.mode==APS_PINNED || p.mode==APS_REVOKED)) apsPolicy=p;
  else apsPolicy.mode=APS_INVALID;
}
static int apsFile(int j,ApsRecord *current,ApsRecord *other) {
  *other=(ApsRecord){0};
  if (j<0 || j>=COUNT || (nodes[j].type!=APP && nodes[j].type!=PKG) ||
      hidden(j) || !apsRead((B *)files[j],nodes[j].size,current)) return 0;
  char *id=((Package *)files[j])->id;
  if (nodes[j].type==APP && (nodes[j].parent!=APPS || !eq(nodes[j].name,id))) return 0;
  U extra=nodes[j].size-current->length;
  if (!extra) return 1;
  return nodes[j].type==APP && current->revision &&
         apsRead(current->bytes+current->length,extra,other) && other->length==extra &&
         other->revision && other->revision!=current->revision &&
         eq(id,((Package *)other->bytes)->id);
}
static int apsAllowed(ApsRecord r) {
  if (!r.revision) return apsPolicy.mode==APS_OPEN;
  return apsPolicy.mode==APS_PINNED && apsSignature(r,apsPolicy.pin);
}
static int apsLaunch(int id) {
  ApsRecord r,other;
  return apsFile(id,&r,&other) && nodes[id].type==APP && apsAllowed(r);
}
// Write the active and alternate version together. No second index commit is
// necessary, including during rollback. Restore the in-memory view on failure.
static int apsCommit(char *id,const B *data,U size) {
  static B old[CAP];
  if (!size || size>=CAP || !mounted || !syncVolume()) return 0;
  int i=idByName(APPS,id),fresh=i<0;
  if (fresh) i=create(APPS,id,APP);
  if (i<0 || nodes[i].type!=APP) return 0;
  Node saved=nodes[i];
  memcpy(old,files[i],CAP);
  memset(files[i],0,CAP);
  memcpy(files[i],data,size);
  nodes[i].size=size;
  changed[i]=1;
  int ok=syncVolume();
  if (!ok) {
    if (fresh) erase(i);
    else {
      memcpy(files[i],old,CAP);
      nodes[i]=saved;
      if (afs4) a4Now[i]=a4Last[i];
      changed[i]=0;
    }
  } else listDir();
  memset(old,0,sizeof old);
  return ok;
}
static int apsSetPolicy(int source,char *hex,int revoke) {
  B pin[32];
  if (currentUid || !apsHex(hex,pin) || apsPolicy.mode==APS_INVALID) return 0;
  if (revoke) {
    if (apsPolicy.mode!=APS_PINNED || __timingsafe_bcmp(pin,apsPolicy.pin,32)) return 0;
  } else {
    ApsRecord r,other;
    if (apsPolicy.mode==APS_PINNED || !apsFile(source,&r,&other) ||
        nodes[source].type!=PKG || !apsSignature(r,pin)) return 0;
  }
  ApsPolicy p={.tag=0x31504b41,.mode=revoke?APS_REVOKED:APS_PINNED};
  memcpy(p.pin,pin,32);
  if (!apsCommit(apsName,(B *)&p,sizeof p)) return 0;
  apsPolicy=p;
  return 1;
}
static int apsWrite(ApsRecord active,ApsRecord alternate) {
  static B combined[2*APS_MAX];
  U size=active.length+alternate.length;
  memcpy(combined,active.bytes,active.length);
  if (alternate.length) memcpy(combined+active.length,alternate.bytes,alternate.length);
  int result=apsCommit(((Package *)active.bytes)->id,combined,size);
  memset(combined,0,size);
  return result;
}
static int apsInstall(int source) {
  ApsRecord next,old={0},other;
  if (!apsFile(source,&next,&other) || nodes[source].type!=PKG || !apsAllowed(next)) return 0;
  int j=idByName(APPS,((Package *)next.bytes)->id);
  if (j>=0) {
    if (!apsFile(j,&old,&other) || nodes[j].type!=APP) return 0;
    if (old.revision) {
      // A rollback does not reduce the highest accepted revision.
      if (next.revision<=old.revision || next.revision<=other.revision ||
          !apsAllowed(old) || (other.length && !apsAllowed(other))) return 0;
    } else old=(ApsRecord){0}; // no unsigned backup in a signed installation
  }
  return apsWrite(next,old);
}
static int apsSwitch(int id,int restore) {
  ApsRecord active,other;
  if (!apsFile(id,&active,&other) || !other.length ||
      ((other.revision>active.revision)!=restore) || !apsAllowed(active) ||
      !apsAllowed(other)) return 0;
  return apsWrite(other,active);
}
static void apsPrintKey(B pin[32]) {
  char line[33];
  static char *hex="0123456789abcdef";
  for (int j=0;j<2;j++) {
    for (int i=0;i<16;i++) {
      B x=pin[j*16+i];
      line[2*i]=hex[x>>4];
      line[2*i+1]=hex[x&15];
    }
    line[32]=0;
    logline(line);
  }
}
static void apsStatus(void) {
  if (!apsPolicy.mode) logline("SDK mode / unsigned A1 enabled");
  else if (apsPolicy.mode==APS_INVALID) logline("Invalid policy / A1 blocked");
  else {
    logline(apsPolicy.mode==APS_PINNED?"Pinned publisher SHA-256":"Revoked / A1 blocked");
    apsPrintKey(apsPolicy.pin);
  }
}
static void apsVerify(int i) {
  ApsRecord r,other;
  if (!apsFile(i,&r,&other)) { logline("Invalid package");return; }
  if (!r.revision) {
    logline(apsAllowed(r)?"CRC and ABI OK / unsigned":"Unsigned A1 blocked");
    return;
  }
  if (!apsSignature(r,0)) { logline("Invalid signature");return; }
  B pin[32];
  apsPublisher(r,pin);
  logline("Publisher SHA-256");
  apsPrintKey(pin);
  logCount("Revision        ",r.revision);
  logCount("Alternate       ",other.revision);
  if (!apsAllowed(r)) logline("Signature OK / untrusted publisher");
  else if (other.length && !apsAllowed(other)) logline("Invalid alternate signature");
  else logline("APS1 signature and publisher OK");
}
