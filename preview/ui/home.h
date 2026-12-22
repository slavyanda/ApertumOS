static int guestHome(void){
  int d=resolve("/home/guest");
  return directory(d)?d:ROOT;
}
#include "examples.h"
static void samplePackage(char *name,B *data,U size){
  if(!verified((Package *)data,size)||idByName(INBOX,name)>=0)return;
  int i=create(INBOX,name,PKG);
  if(i>=0){memcpy(files[i],data,size);nodes[i].size=size;}
}
static void homeInit(void){
  if(!mounted)return;
  int h=guestHome();
  if(h!=ROOT && fs.pad[4]!=79){
    char *dirs[]={"Documents","Pictures","Projects"};
    for(int i=0;i<3;i++)if(idByName(h,dirs[i])<0)create(h,dirs[i],DIR);
    int j=create(h,"start.txt",TXT);
    if(j>=0){
      copy(files[j],"Добро пожаловать в ApertumOS!\n\n"
        "F12   Поиск файлов и приложений\nF4    Терминал в текущей папке\n"
        "F5    Настройки и состояние диска\n\n"
        "В терминале попробуйте\n"
        "echo hello > Documents/demo.txt\n"
        "cat Documents/demo.txt | wc -l\n"
        "open Documents\n\n"
        "В режиме Live данные остаются только в памяти.");
      nodes[j].size=length(files[j]);
    }
    samplePackage("counter.ospkg",example_counter,sizeof example_counter);
    samplePackage("dice.ospkg",example_dice,sizeof example_dice);
    fs.pad[4]=79;
  }
}
// Compare the last committed index with a fresh read and verify each extent.
// No writes or replacement of the working copy. AFS3.DAT uses BASE-relative LBAs.
static int checkDisk(void){
  static Index idx;static B data[CAP];
  if(liveMode||!mounted||ioError||slot<0)return -1;
  if(!transfer(META+slot*512,&idx,421,0)||idx.magic!=0x33534641||
     idx.gen!=generation||idx.crc!=indexCrc(&idx)||!same(&idx,&lastFs,sizeof idx))return 0;
  for(int i=0;i<COUNT;i++){
    Node *n=idx.node+i;
    if(!n->type||n->type==DIR)continue;
    if(n->bank>1||n->size>=CAP)return 0;
    if(n->size&&!transfer(extent(i,n->bank),data,(n->size+511)/512,0))return 0;
    if(checksum(data,n->size)!=n->crc)return 0;
  }
  return 1;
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
