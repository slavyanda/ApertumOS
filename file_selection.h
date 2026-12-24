// selection and fileAnchor are absolute indices in focusList. The viewport
// starts on a page boundary for keyboard navigation and advances one row
// at a time during a drag. Only the focused window owns pointer capture.
static int fileAnchor=-1, filePressed;
static int fileMoved, fileStartX, fileStartY, fileTop, fileStartRow;
static int fileDirection;
static L fileNextScroll, fileClickTime;
static int fileClickId=-1, fileClickX, fileClickY, fileDouble;
static L fileClock(void) {
#ifdef APERTUM_VM
  return ticks;
#else
  return runtimeClock;
#endif
}

static int fileFirst(void) { return fileAnchor<0 ? selection : min(fileAnchor,selection); }
static int fileLast(void)  { return fileAnchor<0 ? selection : max(fileAnchor,selection); }
static int fileCount(void) { return items ? fileLast()-fileFirst()+1 : 0; }
static int fileViewport(void) {
  return min(page*FILE_ROWS+fileShift,max(0,items-FILE_ROWS));
}
// Scrolling is independent of the selected range. In particular a drag
// must not arm a double-click on a different file under the pointer.
static void fileSetFirst(int first) {
  first=clamp(first,0,max(0,items-FILE_ROWS));
  page=first/FILE_ROWS;
  fileShift=first%FILE_ROWS;
  fileClickId=-1;
}

static void clearRange(void) {
  filePressed=0;
  fileAnchor=-1;
  fileClickId=-1;
}

static int fileRowAtPointer(void) {
  int row=clamp((my-fileTop)/36,0,FILE_ROWS-1);
  return min(items-1,fileViewport()+row);
}

static void filePress(int x,int y) {
  int prior=fileClickId;
  clearRange();
  if (!items || !hit(x-6,y+44,586,292)) return;
  fileTop=y+52;
  fileStartRow=fileViewport();
  // Empty space must never target the last file on a partial page.
  int row=fileRowAtPointer();
  if (!hit(x,fileTop+(row-fileStartRow)*36,570,34)) return;
  selection=fileAnchor=row;
  fileDouble=prior==focusList[selection] && fileClock()-fileClickTime<=50 &&
             mx>=fileClickX-4 && mx<=fileClickX+4 && my>=fileClickY-4 && my<=fileClickY+4;
  fileMoved=fileDirection=0;
  fileStartX=mx;
  fileStartY=my;
  filePressed=1;
  notice="";
}

static int fileCaptureValid(void) {
  return items && front()==FILES && !lock && !menu && !popup && !form && pkgView<0;
}

static void fileMotion(int down) {
  if (!filePressed) return;
  if (!fileCaptureValid()) {
    clearRange();
    return;
  }
  if (mx-fileStartX>4 || fileStartX-mx>4 || my-fileStartY>4 || fileStartY-my>4)
    fileMoved=1;
  if (fileMoved) selection=fileRowAtPointer();
  if (down) return;
  filePressed=0;
  if (!fileMoved && !trashView) {
    if (fileDouble) {
      clearRange();
      activateEntry();
    } else {
      fileClickId=focusList[selection];
      fileClickX=mx;
      fileClickY=my;
      fileClickTime=fileClock();
    }
  }
}

// Called even when the mouse is stationary. Wait 220 ms on entering an
// edge, then advance every 100 ms, or every 50 ms well outside the list.
static int fileScrollTick(void) {
  if (!filePressed) return 0;
  if (!(held&1) || !fileCaptureValid()) {
    clearRange();
    return 1;
  }
  if (!fileMoved) return 0;
  int bottom=fileTop+FILE_ROWS*36-2;
  int dir=my<fileTop+12 ? -1 : my>=bottom-12 ? 1 : 0;
  L now=fileClock();
  if (dir!=fileDirection) {
    fileDirection=dir;
    fileNextScroll=now+22;
  }
  if (!dir || now<fileNextScroll) return 0;
  int first=fileViewport();
  if (dir<0 ? !first : first+FILE_ROWS>=items) return 0;
  int outside=max(fileTop-my,my-bottom);
  fileNextScroll=now+(outside>=24 ? 5 : 10);
  // Long lists can be traversed faster by holding farther from the edge.
  int stride=outside>=72 ? 4 : 1;
  first+=dir*(dir<0 ? min(stride,first) : min(stride,items-FILE_ROWS-first));
  fileSetFirst(first);
  selection=fileRowAtPointer();
  return 1;
}

static void drawFileRange(int x,int y) {
  if (!filePressed || !fileMoved) return;
  // Keep the drag origin attached to its row even after it scrolls offscreen.
  int anchorY=fileStartY+(fileStartRow-fileViewport())*36;
  int l=clamp(min(fileStartX,mx),x,x+569), r=clamp(max(fileStartX,mx),l+1,x+570);
  int t=clamp(min(anchorY,my),y+52,y+335), b=clamp(max(anchorY,my),t+1,y+336);
  glass(l,t,r-l,b-t,0,ink,40);
  box(l,t,r-l,1,white);
  box(l,b-1,r-l,1,white);
  box(l,t,1,b-t,white);
  box(r-1,t,1,b-t,white);
}

// Capture the complete range for the confirmation dialog, including rows
// outside the viewport. A single protected row rejects the entire request.
static int batch[COUNT], batchCount;
static int removableFile(int id,int permanent) {
  if (id<=0 || id>=INBOX || !nodes[id].type || nodes[id].type==APP) return 0;
  if (permanent) return trashView && nodes[id].flags;
  return !trashView && nodes[id].parent==(U)cwd && !hidden(id) && !under(cwd,id);
}
static int captureBatch(int permanent) {
  batchCount=0;
  for (int row=fileFirst();row<=fileLast() && row<items;row++) {
    int id=focusList[row];
    if (!removableFile(id,permanent)) {
      batchCount=0;
      notice="Исключите системные записи из выделения";
      return 0;
    }
    batch[batchCount++]=id;
  }
  return batchCount>0;
}
static int applyBatch(int permanent) {
  // Recheck before writing. A folder may have changed while the prompt
  // was open, and items must never be substituted by their new row index.
  if (!batchCount || batchCount!=fileCount()) return 0;
  for (int i=0;i<batchCount;i++)
    if (batch[i]!=focusList[fileFirst()+i] || !removableFile(batch[i],permanent))
      return 0;
  for (int i=0;i<batchCount;i++) {
    if (permanent) purge(batch[i]);
    else if (!recycle(batch[i])) return 0;
  }
  return 1;
}

static int restoreRange(void) {
  // A separately recycled child can precede its parent in the trash.
  // Retry blocked rows only while at least one entry is being restored.
  int pending=fileCount(), progress;
  do {
    progress=0;
    for (int row=fileFirst();row<=fileLast() && row<items;row++) {
      int id=focusList[row];
      if (nodes[id].flags && restore(id)) progress++;
    }
    pending-=progress;
  } while (pending && progress);
  return pending==0;
}
