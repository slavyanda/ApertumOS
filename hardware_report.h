// A local, opt-in inventory. Omit machine and volume identifiers, serials,
// network addresses, user and file names. No network or USB writes here.
typedef struct { char *bytes; U size; } HwText;
static void hwStr(HwText *t,const char *s) {
  while (*s && t->size<CAP-1) t->bytes[t->size++]=*s++;
  t->bytes[t->size]=0;
}
static void hwHex(HwText *t,U number,U digits) {
  while (digits && t->size<CAP-1) {
    --digits;
    t->bytes[t->size++]="0123456789abcdef"[(number>>(4*digits))&15];
  }
  t->bytes[t->size]=0;
}
static void hwValue(HwText *t,const char *s,L number) {
  hwStr(t,s);
  hwStr(t,decimal64(number));
}
static void hwUsb(HwText *t) {
  for (U host=0;host<xCount;host++) {
    XController *c=xHosts+host;
    hwValue(t,"\nxHCI ",host);
    hwStr(t,c->running?" running":" stopped");
    hwValue(t," ports=",c->ports);
    hwValue(t," completions=",c->completions);
    hwValue(t," errors=",c->errors);
    for (U i=0;i<X_SLOTS;i++) {
      XDevice *d=c->dev+i;
      if (!d->port) continue;
      hwValue(t,"\n  root=",d->port);
      hwStr(t," route=");
      hwHex(t,d->route,5);
      hwStr(t,d->kind==X_KEYBOARD?" keyboard":d->kind==X_POINTER?" pointer":
              d->kind==X_HUB?" hub":d->kind==X_STORAGE?" storage":" unsupported");
      if (d->slot) hwValue(t," speed-id=",d->speed);
      if (d->failed) hwStr(t," failed");
    }
  }
}

static void hwInventory(HwText *t) {
  U a,b,c,d;
  char vendor[13]={0};
  asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0));
  memcpy(vendor,&b,4);
  memcpy(vendor+4,&d,4);
  memcpy(vendor+8,&c,4);
  for (U i=0;i<12;i++)
    if (vendor[i]<32 || vendor[i]>126) vendor[i]='?';
  hwStr(t,"ApertumOS Native " NATIVE_VERSION " hardware report v1");
  hwStr(t,liveMode?" / Live RAM":afs4?" / AFS4":" / AFS3");
  hwStr(t,"\nCPU ");
  hwStr(t,vendor);
  if (a>=1) {
    asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    hwStr(t," signature=");
    hwHex(t,a,8);
  }
  hwValue(t," online=",smpOnline);
  hwValue(t," MADT=",apLayout.available);
  hwValue(t," start-errors=",smpFailed);
  hwValue(t,"\nRAM managed KiB=",4ULL*frameTotal);
  hwValue(t," free KiB=",4ULL*frameFree);
  hwValue(t," NX=",!!nxBit);
  hwValue(t," ring3=",userReady());
  hwValue(t," self-test=",userTestError);
  hwValue(t,"\nDisplay ",W);
  hwValue(t,"x",H);
  hwStr(t,vg.active?" VirtIO GPU":svgaDamage?" VMSVGA":" GOP");
  hwValue(t," EDID=",edidFound);
  hwValue(t," safe=",safeBoot);
  hwStr(t,"\nNetwork ");
  hwStr(t,!nic?"unavailable":vn.dev?"VirtIO Net":intelName);
  hwValue(t," link=",ethernetLink());
  hwStr(t,"\nAudio ");
  hwStr(t,audioName());
  hwValue(t," HDA-status=",hda.error);
  hwValue(t,"\nPS/2 mouse=",psMouseReady);
  hwValue(t," VirtIO input=",!!vi.common);
  hwUsb(t);
  hwValue(t,"\nDisks AHCI=",ahciCount);
  hwValue(t," NVMe=",nvCount);
  hwValue(t," VirtIO=",vbCount);
  hwValue(t," overflow=",driveOverflow);
  hwValue(t," ambiguous=",ambiguousVolume);
  for (U i=0;i<DRIVE_LIMIT;i++) {
    Drive *drive=drives+i;
    if (!drive->request && drive!=systemDrive) continue;
    hwStr(t,"\n  ");
    hwStr(t,drive->name);
    hwValue(t," MiB=",drive->sectors/2048);
    if (drive==systemDrive) hwStr(t," system");
    if (drive->failed) hwStr(t," failed");
  }
  hwValue(t,"\nPCI buses=",pciBusCount);
  hwValue(t," functions=",pciFunctionCount);
  hwValue(t," ignored-bridges=",pciRejected);
  hwStr(t,"\nBDF     vendor:device class  rev");
  for (U i=0;i<pciFunctionCount;i++) {
    if (t->size+80>=CAP) {
      hwStr(t,"\n[PCI list truncated]");
      break;
    }
    U key=pciDevice(i),id=pciRead(key),rev=pciRead(key+8);
    hwStr(t,"\n");
    hwHex(t,key>>16,2);
    hwStr(t,":");
    hwHex(t,(key>>11)&31,2);
    hwStr(t,".");
    hwHex(t,(key>>8)&7,1);
    hwStr(t," ");
    hwHex(t,id,4);
    hwStr(t,":");
    hwHex(t,id>>16,4);
    hwStr(t,"     ");
    hwHex(t,rev>>8,6);
    hwStr(t," ");
    hwHex(t,rev,2);
  }
  hwStr(t,"\n");
}

static void hardwareReport(void) {
  if (!svcAdmin()) { logline("Administrator required");return; }
  if (!mounted || ioError || !directory(cwd) || cwd==INBOX || cwd==APPS ||
      streamActive()) {
    logline("Select a writable folder and finish file transfers");
    return;
  }
  int id=create(cwd,"apinfo.txt",TXT);
  if (id<0) { logline("Cannot create apinfo.txt / file exists or volume full");return; }
  HwText report={files[id],0};
  hwInventory(&report);
  listDir();
  logline(syncVolume()?"Created apinfo.txt":"Save failed");
}
