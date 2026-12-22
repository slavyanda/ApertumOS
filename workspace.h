// Home directory and ephemeral VFS mounts. Never shadow existing user data.
static int guestHome(void){
  int d=resolve("/home/guest");
  return directory(d)?d:ROOT;
}
static int ensureDir(int parent,char *name){
  int d=idByName(parent,name);
  if(d<0)d=create(parent,name,DIR);
  return directory(d)?d:-1;
}
static int sample(int parent,char *name,char *body){
  if(!directory(parent)||idByName(parent,name)>=0)return -1;
  int i=create(parent,name,TXT);
  if(i>=0){copy(files[i],body);nodes[i].size=length(body);}
  return i;
}
enum { PROC_DIR, DEV_DIR, VERSION_NODE, UPTIME_NODE, MEMORY_NODE, NULL_NODE, VCOUNT };
static int vnodes[VCOUNT]={-1,-1,-1,-1,-1,-1};
static int ephemeral(int index,int parent,char *name,int type){
  if(parent<0 || idByName(parent,name)>=0)return -1;
  int id=create(parent,name,type);
  if(id>=0){vnodes[index]=id;virtualNode[id]=type!=DIR;changed[id]=0;}
  return id;
}
static void unixRefreshVirtual(void){
  for(int j=VERSION_NODE;j<VCOUNT;j++) {
    int i=vnodes[j]; if(i<0)continue;
    char *s=files[i];s[0]=0;
    if(j==VERSION_NODE)copy(s,"ApertumOS Unix 0.7.0.3-prev x86_64\n");
    if(j==UPTIME_NODE){copy(s,num(uptime));copy(s+length(s),".00\n");}
    if(j==MEMORY_NODE){
      copy(s,"UEFIAvailableAtBoot: ");copy(s+length(s),num(ram/256));
      copy(s+length(s)," MiB\nFramebuffer: ");
      copy(s+length(s),num(surfaceBytes/1024));copy(s+length(s)," KiB\n");
    }
    nodes[i].size=length(s);
    if(file==i)pos=min(pos,(int)nodes[i].size);
  }
}
static void unixHome(void){
  if(!mounted)return;
  int h=guestHome();
  if(h!=ROOT && fs.pad[1]!=0x52){
    ensureDir(h,"Documents"); ensureDir(h,"Pictures"); ensureDir(h,"Projects");
    int i=sample(h,"start.txt",
       "Добро пожаловать в ApertumOS Unix!\n\n"
       "Здесь ваша домашняя папка /home/guest.\n"
       "Файлы и терминал работают с одной папкой.\n\n"
       "F2   Файлы           F4   Терминал\n"
       "F5   Настройки       F7   Сменить язык\n"
       "F12  Поиск           F9   Питание\n"
       "F5 и 5   Разрешение экрана\n\n"
       "Попробуйте в терминале\n"
       "cat notes.txt | sort | uniq -c\n"
       "echo hello > Documents/demo.txt\n"
       "open Documents/demo.txt\n\n"
       "В режиме Live изменения исчезнут после перезагрузки.");
    sample(h,"notes.txt","router\nswitch\nrouter\nserver\n");
    sample(idByName(ROOT,"etc"),"os-release","NAME=ApertumOS\nVERSION_ID=0.7.0.3-prev\n");
    if(file==0&&i>=0){file=i;pos=length(files[i]);}
    fs.pad[1]=0x52;
  }
  int p=ephemeral(PROC_DIR,ROOT,"proc",DIR);
  int d=ephemeral(DEV_DIR,ROOT,"dev",DIR);
  ephemeral(VERSION_NODE,p,"version",TXT);
  ephemeral(UPTIME_NODE,p,"uptime",TXT);
  ephemeral(MEMORY_NODE,p,"meminfo",TXT);
  ephemeral(NULL_NODE,d,"null",TXT);
  if(p>=0)virtualNode[p]=1;
  if(d>=0)virtualNode[d]=1;
  unixRefreshVirtual();
}
// Display paths are allowed to elide leading components, real paths are intact.
static char *displayPath(int d,int limit) {
  static char path[520];
  int n=sizeof path-1;
  path[n]=0;
  if(d==ROOT)return "/";
  while(d!=ROOT){
    char *name=nodes[d].name; int len=length(name);
    if(n<len+1)break;
    n-=len;memcpy(path+n,name,len);path[--n]='/';d=nodes[d].parent;
  }
  int start=tailStart(path,sizeof path-1,limit-3);
  if(start>n){path[start-3]=path[start-2]=path[start-1]='.';return path+start-3;}
  return path+n;
}
