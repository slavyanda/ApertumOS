#ifndef APERTUM_FRESH_OUTPUT
#define APERTUM_FRESH_OUTPUT
// A user-selected target is bound to the identity of its parent directory.
// A delayed save can never replace an existing file or follow a reused inode.
static int freshTarget(char *path,U *dir,U *serial,char *name) {
  if (!*path || length(path)>255) return 0;
  char copyPath[256],*leaf;
  copy(copyPath,path);
  int d=destination(copyPath,&leaf);
  if (!directory(d) || d==INBOX || d==APPS || hidden(d) || !legal(leaf) ||
      idByName(d,leaf)>=0) return 0;
  *dir=d;
  *serial=nodeSerial[d];
  copy(name,leaf);
  return 1;
}
static int freshWrite(U dir,U serial,char *name,const B *data,U n) {
  if (currentUid<0 || lock || !mounted || ioError || streamActive() || n>=CAP ||
      dir>ROOT || dir==APPS || dir==INBOX || nodeSerial[dir]!=serial ||
      !directory(dir) || hidden(dir) || idByName(dir,name)>=0 ||
      !profileSpace() || !syncVolume()) return 0;
  int i=create(dir,name,TXT);
  if (i<=0) return 0;
  memcpy(files[i],data,n);
  files[i][n]=0;
  if (!syncVolume()) { erase(i);return 0; }
  listDir();
  return 1;
}
#endif
