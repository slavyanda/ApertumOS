// Complete a plain word at the caret. Never execute or rewrite a quoted fragment.
static void completeWord(void){
  static char *cmd[]={"cat","cd","clear","cp","echo","exit","files","grep","head",
    "help","id","kill","mouse","nice","pkg","run","ls","mkdir","mv","net","open","ps","pwd","ren","rm","rmdir",
    "settings","sort","sync","tail","touch","uname","uniq","video","wc","whoami"};
  int a=cursor,k=cursor;
  while(a>0 && line[a-1]!=' ' && line[a-1]!='|' && line[a-1]!='<' && line[a-1]!='>')a--;
  for(int j=a;j<cursor;j++)if(line[j]==34||line[j]==39||line[j]==92)return;
  while(k>a && line[k-1]!='/')k--;
  int dir=cwd;char path[LINE];
  if(k>a) {
    memcpy(path,line+a,k-a);path[k-a]=0;
    if(path[0]=='~'&&path[1]=='/'){
      char home[LINE+20]="/home/guest";copy(home+11,path+1);dir=resolve(home);
    }else dir=resolve(path);
    if(!directory(dir))return;
  }
  int isCmd=(a==0 && k==a), count=0, prefix=cursor-k;
  int end=isCmd?(int)(sizeof cmd/sizeof *cmd):COUNT;
  int first=0,common=0;
  char *base=0;
  for(int j=0;j<end;j++){
    if(!isCmd && (!nodes[j].type || nodes[j].flags || nodes[j].parent!=dir))continue;
    char *s=isCmd?cmd[j]:nodes[j].name;
    if(length(s)<prefix||memcmp(s,line+k,prefix))continue;
    if(!count++){first=j;base=s;common=length(s);}
    else{
      int q=prefix;while(q<common && base[q]==s[q])q++;
      common=q;
    }
  }
  if(!count)return;
  if((B)base[common]>=128 && ((B)base[common]&192)==128)common--;
  char addition[520]; int len=0;
  for(int j=prefix;j<common;j++){
    char c=base[j];
    if(c==' '||c==34||c==39||c==92||c=='|'||c=='>'||c=='<')addition[len++]=92;
    addition[len++]=c;
  }
  if(count==1 && !line[cursor])addition[len++]=(!isCmd && directory(first))?'/':' ';
  if(length(line)+len>=LINE)return;
  memmove(line+cursor+len,line+cursor,length(line+cursor)+1);
  memcpy(line+cursor,addition,len);cursor+=len;
}
