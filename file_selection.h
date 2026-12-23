// Defer opening until release. A drag across rows selects a range on the
// current page, even if the pointer leaves the list before mouse-up.
static int filePressed, fileMoved, fileAnchor=-1, fileStartX, fileStartY, fileTop;
static int fileFirst(void) { return fileAnchor<0 ? selection : min(fileAnchor,selection); }
static int fileLast(void)  { return fileAnchor<0 ? selection : max(fileAnchor,selection); }
static int fileCount(void) { return fileLast()-fileFirst()+1; }
static void clearRange(void) {
  filePressed=fileMoved=0;
  fileAnchor=-1;
}
static void filePress(int x,int y) {
  clearRange();
  if (!items || !hit(x-6,y+44,586,292)) return;
  fileTop=y+52;
  int row=clamp((my-fileTop)/36,0,7);
  int last=min(items-1,page*8+7);
  selection=fileAnchor=min(last,page*8+row);
  // A press on an empty part of the list must not open the last file.
  fileMoved=!hit(x,fileTop+(selection%8)*36,570,34);
  fileStartX=mx;
  fileStartY=my;
  filePressed=1;
  notice="";
}
static void fileMotion(int down) {
  if (front()!=FILES || lock || menu || popup || form || pkgView>=0) {
    clearRange();
    return;
  }
  if (mx-fileStartX>4 || fileStartX-mx>4 || my-fileStartY>4 || fileStartY-my>4)
    fileMoved=1;
  if (fileMoved)
    selection=clamp(page*8+(my-fileTop)/36,page*8,min(items-1,page*8+7));
  if (down) return;
  filePressed=0;
  if (!fileMoved && !trashView) {
    clearRange();
    activateEntry();
  }
}
static void drawFileRange(int x,int y) {
  if (fileCount()>1) {
    txt(x+362,y+8,mint,num(fileCount()));
    if (filePressed) {
      int l=clamp(min(fileStartX,mx),x,x+569), r=clamp(max(fileStartX,mx),l+1,x+570);
      int t=clamp(min(fileStartY,my),y+52,y+335), b=clamp(max(fileStartY,my),t+1,y+336);
      glass(l,t,r-l,b-t,0,ink,40);
      box(l,t,r-l,1,white);
      box(l,b-1,r-l,1,white);
      box(l,t,1,b-t,white);
      box(r-1,t,1,b-t,white);
    }
  }
}
