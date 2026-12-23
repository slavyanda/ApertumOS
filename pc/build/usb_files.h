// UEFI USB storage adapter. Refresh on every command, do not cache handles.
// Only USB-backed Simple File System volumes qualify. Never use a raw LBA.
static U usbPathGuid[]={0x09576e91,0x11d26d3f,0xa000398e,0x3b7269c9};
static int usbPath(void *handle){
  B *node=0;
  if(services[19](handle,usbPathGuid,&node)||!node)return 0;
  int found=0;
  for(int hops=0;hops<64;hops++){
    U len=(U)node[2]|((U)node[3]<<8);
    if(len<4||len>4096)return 0;
    if(node[0]==0x7f)return node[1]==0xff && len==4 && found;
    if(node[0]==3 && ((node[1]==5 && len==6)||(node[1]==15 && len==11)||
       (node[1]==16 && len>=10 && !(len&1))))found=1;
    node+=len;
  }
  return 0;
}
// ApertumOS text glyphs cover ASCII and the UTF-8 D0/D1 ranges.
// Only accept one FAT path component, never a path supplied by the caller.
static int usbName(const char *name,PcChar *wide){
  int i=0;
  const B *p=(const B *)name;
  if(!*p || *p==' ' || length(name)>255)return 0;
  while(*p){
    U c=*p++;
    if(c>=128){
      if((c!=208 && c!=209)||(*p&192)!=128)return 0;
      c=((c&31)<<6)|(*p++&63);
    }
    if(c<32||c==127||c=='/'||c=='\\'||c==':'||c=='*'||c=='?'||
       c=='"'||c=='<'||c=='>'||c=='|')return 0;
    wide[i++]=(PcChar)c;
  }
  wide[i]=0;
  return i>0 && wide[i-1]!='.' && wide[i-1]!=' ';
}
static int usbDisplayName(char out[256],const PcChar *s,L count){
  U n=0;
  for(L i=0;i<count;i++){
    U c=s[i];
    if(!c){out[n]=0;return 1;}
    if(c>=1024&&c<1152){
      if(n>253)return 0;
      out[n++]=(char)(192|(c>>6));
      out[n++]=(char)(128|(c&63));
    }else{
      if(n>=255)return 0;
      out[n++]=c>=32&&c<127?(char)c:'?';
    }
  }
  return 0;
}
static int usbText(const B *p,L n){
  for(L i=0;i<n;i++){
    B c=p[i];
    if(c<32 && c!=9 && c!=10 && c!=13)return 0;
    if(c==127)return 0;
    if(c>=128 && ((c!=208&&c!=209)||++i>=n||(p[i]&192)!=128))return 0;
  }
  return 1;
}
static void usbList(PcFile *dir){
  L info[128];
  int shown=0;
  for(int i=0;i<512;i++){
    L n=sizeof info;
    if(dir->read(dir,&n,info)){logline("Cannot read USB directory");return;}
    if(!n){if(!shown)logline("USB root is empty");return;}
    if(n<82||n>sizeof info||info[0]<82||info[0]>n){
      logline("Invalid USB directory entry");return;
    }
    char row[260]="    ";
    if(info[9]&16)memcpy(row,"[D] ",4);
    if(!usbDisplayName(row+4,(PcChar*)(info+10),(info[0]-80)/2))
      copy(row+4,"[long or invalid name]");
    if(eq(row+4,".")||eq(row+4,".."))continue;
    logline(row);shown++;
    if(shown>=LOG_ROWS-4){logline("Listing limited to terminal history");return;}
  }
  logline("USB directory scan limit reached");
}
static B usbBuffer[CAP] __attribute__((aligned(16)));
static void usbGet(PcFile *dir,char *name,PcChar *wide){
  if(!mounted||cwd==INBOX||cwd==APPS||!directory(cwd)||trashView){
    logline("Select a writable AFS3 directory");return;
  }
  if(idByName(cwd,name)>=0){logline("Local file already exists");return;}
  PcFile *f=0;
  if(dir->open(dir,&f,wide,1ULL,0ULL)||!f){logline("Cannot open USB file");return;}
  L info[128],n=sizeof info;
  if(f->info(f,pcFileInfo,&n,info)||n<80||n>sizeof info||(info[9]&16)||info[1]>=CAP){
    pcClose(f);logline("Need a regular file, maximum 131071 bytes");return;
  }
  n=info[1];
  if(n && !pcIO(f,usbBuffer,n,0)){
    pcClose(f);logline("USB read failed");return;
  }
  pcClose(f);
  int id=create(cwd,name,usbText(usbBuffer,n)?TXT:BIN);
  if(id<0){logline("Cannot create local file");return;}
  memcpy(files[id],usbBuffer,n);
  files[id][n]=0;
  nodes[id].size=(U)n;
  listDir();
  if(!syncVolume())logline("Read OK. Local save failed, use sync");
  else logline(liveMode?"Imported into Live RAM":"Imported into AFS3");
}
static void usbPut(PcFile *dir,char *name,PcChar *wide,int ro){
  if(ro){logline("USB volume is read-only");return;}
  int id=idByName(cwd,name);
  if(id<0||id>=COUNT||nodes[id].type==DIR||trashView){
    logline("Select a file from the current directory");return;
  }
  L n=nodes[id].type==TXT?(L)length(files[id]):nodes[id].size;
  if(n>=CAP){logline("Local file too large");return;}
  PcFile *f=0;
  L status=dir->open(dir,&f,wide,1ULL,0ULL);
  if(!status){pcClose(f);logline("USB name already exists. No overwrite");return;}
  if(status!=PC_MISSING){logline("Cannot check USB destination");return;}
  f=0;
  if(dir->open(dir,&f,wide,PC_NEW,0ULL)||!f){logline("Cannot create USB file");return;}
  L info[128],sz=sizeof info;
  if(f->info(f,pcFileInfo,&sz,info)||sz<80||sz>sizeof info||info[1]||(info[9]&16)){
    pcClose(f);logline("USB destination changed. No data written");return;
  }
  if((n&&!pcIO(f,files[id],n,1))||f->flush(f)||f->setpos(f,0ULL)||
      (n&&(!pcIO(f,usbBuffer,n,0)||memcmp(usbBuffer,files[id],n)))){
    pcClean(f);logline("USB verification failed. Check drive");return;
  }
  if(f->close(f))logline("USB close failed. Check drive");
  else logline("Exported and verified");
}
static void usbSummary(void){
  char status[100]="USB HID: keyboards ";
  copy(status+length(status),num(usbHidKeyboards));
  copy(status+length(status),", mice ");
  copy(status+length(status),num(usbHidMice));
  logline(status);
  if(pcSources[0].device)logline("UEFI Simple Pointer");
  if(pcSources[1].device)logline("UEFI Absolute Pointer");
  logline("Insert: keyboard mouse");
}
static int usbCommand(char *cmd){
  if(!eq(cmd,"usb")&&(length(cmd)<4||memcmp(cmd,"usb ",4)))return 0;
  char args[LINE];copy(args,cmd);
  char *cur=args;
  word(&cur);
  char *op=word(&cur),*name=word(&cur);
  while(*cur==' ')cur++;
  int status=!*op||eq(op,"rescan");
  int get=eq(op,"get"),put=eq(op,"put"),ls=eq(op,"ls");
  PcChar wide[256];
  if(*cur||(!status&&!ls&&!get&&!put)||((get||put)?!usbName(name,wide):*name!=0)){
    logline("usb | usb rescan | usb ls | usb get NAME | usb put NAME");
    logline("Single filename in USB root. Quote spaces.");return 1;
  }
  if(eq(op,"rescan"))usbHidRescan();
  if(status)usbSummary();
  if(!pcDevice){logline("USB disabled: boot volume unknown");return 1;}
  void **list=0,*found=0;L n=0;
  if(services[39]((void*)2,pcFsID,0,&n,&list)||!list){
    logline("No USB data volume");return 1;
  }
  int count=0;
  for(L i=0;i<n;i++){
    void *h=list[i];
    if(!h||h==pcDevice||h==pcVolume||!usbPath(h))continue;
    found=h;
    count++;
  }
  if(list)services[9](list);
  if(count!=1){
    logline(count?"Connect only one USB data volume":"No separate USB data volume");
    return 1;
  }
  PcFile *dir=pcRoot(found);
  if(!dir){logline("USB volume unavailable");return 1;}
  PcInfo v={0};L sz=sizeof v;
  if(dir->info(dir,pcFsInfo,&sz,&v)||sz<38||sz>sizeof v||v.free>v.total){
    pcClose(dir);logline("Cannot read USB volume information");return 1;
  }
  if(status){
    char label[256];char row[320]="USB ";
    if(!usbDisplayName(label,v.label,min(256,(sz-36)/2))||!label[0])copy(label,"(no label)");
    copy(row+length(row),label);
    copy(row+length(row),v.readonly?" (read-only) ":" ");
    copy(row+length(row),num((int)((v.free>>20)>2147483647ULL?2147483647ULL:v.free>>20)));
    copy(row+length(row)," MiB free");logline(row);
    logline("usb ls | usb get NAME | usb put NAME");
  }
  else if(ls)usbList(dir);
  else if(get)usbGet(dir,name,wide);
  else usbPut(dir,name,wide,v.readonly);
  pcClose(dir);return 1;
}
