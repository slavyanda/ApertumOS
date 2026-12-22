// Grid and list share the same selection, page and hit testing.
static int gridView(void){return fs.pad[5]!=1;}
static int itemHit(int x,int y,int i){
  return gridView()?hit(x+143*(i%4),y+46+139*(i/4),138,132):hit(x,y+48+i*35,570,33);
}
static int activatePackage(int j){
  if(!okPkg(j)||nodes[j].type!=APP)return 0;
  for(int a=BUILTIN;a<N;a++)
    if(win[a].active&&!proc[a].halted&&eq(((Package*)proc[a].code)->id,((Package*)files[j])->id)){
      openapp(a);return 1;
    }
  return spawn(j);
}
static char clipFile[CAP],clipLeaf[256];
static int clipType,clipSize;
static void fileClipboard(int paste){
  if(!mounted||ioError){notice="Проверьте накопитель в настройках";return;}
  if(trashView){notice="Сначала восстановите файл";return;}
  if(!paste){
    clipType=0;
    if(!items){notice="Выберите файл";return;}
    int j=focusList[selection];Node *n=nodes+j;
    if(n->type!=TXT&&n->type!=BIN){notice="Выберите текстовый или двоичный файл";return;}
    clipSize=n->type==TXT?length(files[j]):(int)n->size;
    if(clipSize<0||clipSize>=CAP)return;
    clipType=n->type;copy(clipLeaf,n->name);memcpy(clipFile,files[j],clipSize);
    notice="Скопировано. Откройте папку и нажмите Ctrl+V";return;
  }
  if(!clipType){notice="Сначала скопируйте файл";return;}
  if(cwd==INBOX||cwd==APPS){notice="Выберите личную папку";return;}
  char name[256];copy(name,clipLeaf);
  for(int k=1;idByName(cwd,name)>=0&&k<=COUNT;k++){
    copy(name,"copy-");copy(name+5,num(k));copy(name+length(name),"-");
    if(length(name)+length(clipLeaf)>255){notice="Сократите имя файла";return;}
    copy(name+length(name),clipLeaf);
  }
  int j=create(cwd,name,clipType);
  if(j<0){notice="Невозможно создать копию. Проверьте место";return;}
  memcpy(files[j],clipFile,clipSize);nodes[j].size=clipSize;
  if(!syncVolume()){erase(j);listDir();notice="Ошибка записи копии";return;}
  listDir();
  for(int i=0;i<items;i++)if(focusList[i]==j){selection=i;page=i/8;}
  notice=liveMode?"Копия создана в RAM":"Копия записана на диск";
}
static void centerLabel(int cx,int y,U color,char *s){
  int cols=0;for(int p=0;s[p];p=step(s,p))cols++;
  txt(cx-cols*9/2,y,color,s);
}
static void tile(int x,int y,int row,Node *t){
  int u=x+143*(row%4),v=y+46+139*((row%8)/4);
  int on=row==selection;
  if(on||hit(u,v,138,132))glass(u,v,138,132,14,on?mix(panel,mint,38):light,256);
  int l=u+34,b=v+20;
  if(t->type==DIR){
    glass(l,b,30,18,5,0x3271c6,256);
    glass(l,b+7,70,44,7,0x3271c6,256);
    glass(l+4,b+11,62,18,3,0xe6f4ff,256);
    glass(l,b+14,70,40,6,0x6cc9ff,256);
    glass(l,b+17,70,37,6,0x43aaf3,256);
    for(int k=0;k<23;k++)box(l+2,b+23+k,66,1,mix(0x43aaf3,0x3086e1,k*9));
  }else if(t->type==APP||t->type==PKG){
    glass(l+8,b,54,54,13,0x6054cc,256);
    text(l+17,b+9,0xffffff,"A1",2);
  }else{
    glass(l+13,b,44,55,6,0x90adcf,256);
    glass(l+14,b+1,42,52,5,0xf3f8ff,256);
    box(l+21,b+10,22,4,t->type==TXT?0x3886e0:0x18a882);
    for(int i=0;i<4;i++)box(l+21,b+21+6*i,i==3?16:28,2,0xa0b9d1);
  }
  centerLabel(u+69,v+84,on?mint:white,clipName(t->name,14));
  centerLabel(u+69,v+106,muted,t->type==DIR?"Папка":t->type==TXT?"Текст":t->type==APP?"Программа":t->type==PKG?"Пакет":"Файл");
}
static void quickLook(int x,int y,int j){
  txt(x,y,mint,clipName(nodes[j].name,47));
  button(x+478,y,92,"Закрыть",0);
  card(x,y+44,570,274,ink);
  if(nodes[j].type!=TXT){txt(x+20,y+65,muted,"Нет текстового просмотра");return;}
  char *s=files[j];
  for(int p=0,row=0;row<11 && s[p];row++){
    int start=p;
    for(int col=0;col<58 && s[p] && s[p]!='\n';col++)p=step(s,p);
    char buf[120];memcpy(buf,s+start,p-start);buf[p-start]=0;
    txt(x+18,y+59+22*row,white,buf);
    if(s[p]=='\n')p++;
  }
  txt(x,y+330,muted,"Первые 11 строк     Пробел или Esc   Закрыть");
}
