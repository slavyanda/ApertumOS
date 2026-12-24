// The clipboard keeps references, never detached ownership. A cut leaves
// the source in place until the destination and the entire batch validate.
static struct {
  int dir, count, cut, id[COUNT];
  U serial[COUNT];
} fileClipboard;

static int transferable(int id, int dir, int cut) {
  if (id<0 || id>=INBOX || (cut && id==0) || nodes[id].parent!=(U)dir || hidden(id))
    return 0;
  U type=nodes[id].type;
  return type==TXT || type==BIN || type==PKG;
}

static void stageFiles(int cut) {
  fileClipboard.count=0;
  if (trashView || !items) { notice="Выберите файлы в папке"; return; }
  int n=fileCount();
  for (int i=0;i<n;i++) {
    int id=focusList[fileFirst()+i];
    if (!transferable(id,cwd,cut)) {
      notice="Выберите обычные файлы без папок и системных записей";
      return;
    }
    fileClipboard.id[i]=id;
    fileClipboard.serial[i]=nodeSerial[id];
  }
  fileClipboard.cut=cut;
  fileClipboard.dir=cwd;
  fileClipboard.count=n;
  notice=cut ? "Для перемещения нажмите Ctrl+V в другой папке"
             : "Для копирования нажмите Ctrl+V в другой папке";
}

static void pasteFiles(void) {
  int n=fileClipboard.count, cut=fileClipboard.cut;
  if (!n) { notice="В буфере обмена нет файлов"; return; }
  if (trashView || cwd==APPS || cwd==INBOX || !directory(cwd) || hidden(cwd)) {
    notice="Выберите доступную для записи папку";
    return;
  }
  int available=0;
  for (int i=1;i<INBOX;i++) if (!nodes[i].type && !privateSlot(i)) available++;
  if (!cut && n>available) { notice="Нет места для новых записей"; return; }
  for (int i=0;i<n;i++) {
    int id=fileClipboard.id[i];
    if (nodeSerial[id]!=fileClipboard.serial[i] ||
        !transferable(id,fileClipboard.dir,cut)) {
      fileClipboard.count=0;
      notice="Источник изменился. Выберите файлы заново";
      return;
    }
    if (idByName(cwd,nodes[id].name)>=0) {
      notice="Имя занято. Файлы не заменены";
      return;
    }
  }

  // Commit any prior edits first. On allocation or write failure roll
  // back only this batch and leave every original file accessible.
  if (!syncVolume()) { notice="Ошибка записи. Вставка отменена"; return; }
  int added[COUNT], done=0;
  for (;done<n;done++) {
    int id=fileClipboard.id[done];
    if (cut) {
      nodes[id].parent=cwd;
      added[done]=id;
    } else {
      int copyId=create(cwd,nodes[id].name,nodes[id].type);
      if (copyId<0) break;
      added[done]=copyId;
      nodes[copyId].size=nodes[id].size;
      memcpy(files[copyId],files[id],nodes[id].size);
    }
  }
  if (done<n || !syncVolume()) {
    for (int i=0;i<done;i++) {
      if (cut) nodes[added[i]].parent=fileClipboard.dir;
      else erase(added[i]);
    }
    notice="Не удалось вставить. Исходные файлы сохранены";
    return;
  }
  if (cut) fileClipboard.count=0;
  listDir();
  for (int row=0;row<items;row++)
    if (focusList[row]==added[0]) {
      selection=row;
      page=row/FILE_ROWS;
      break;
    }
  notice=cut ? "Файлы перемещены" : "Файлы скопированы";
}

// Navigation belongs to this Files window, unlike the shared clipboard.
enum { FILE_HISTORY=32 };
typedef struct { int dir, trash; U serial; } FilePlace;
typedef struct { int index, count; FilePlace places[FILE_HISTORY]; } FolderHistory;
static FolderHistory folderHistory;

static void rememberFolder(void) {
  FolderHistory *h=&folderHistory;
  if (h->count) {
    FilePlace p=h->places[h->index];
    if (p.dir==cwd && p.trash==trashView && p.serial==nodeSerial[cwd]) return;
    h->index++;
  }
  if (h->index==FILE_HISTORY) {
    for (int i=1;i<FILE_HISTORY;i++) h->places[i-1]=h->places[i];
    h->index--;
  }
  h->places[h->index]=(FilePlace){cwd,trashView,nodeSerial[cwd]};
  h->count=h->index+1;
}

static void visitFolder(int d, int trash) {
  rememberFolder();
  trashView=trash;
  cwd=d;
  selection=0;
  listDir();
  rememberFolder();
  notice="";
}

static void traverseFolders(int step) {
  rememberFolder();
  FolderHistory *h=&folderHistory;
  for (int j=h->index+step;j>=0 && j<h->count;j+=step) {
    FilePlace p=h->places[j];
    if (p.serial!=nodeSerial[p.dir] || !directory(p.dir) || hidden(p.dir)) continue;
    h->index=j;
    cwd=p.dir;
    trashView=p.trash;
    selection=0;
    listDir();
    notice="";
    return;
  }
}

static void fileSelectAll(void) {
  if (!items) return;
  clearRange();
  fileAnchor=0;
  selection=items-1;
  notice="";
}

static void fileNavigate(int row,int extend) {
  if (!items) return;
  if (!extend) clearRange();
  else if (fileAnchor<0) fileAnchor=selection;
  selection=clamp(row,0,items-1);
  // Reveal the cursor with the smallest possible displacement.
  fileSetFirst(clamp(fileViewport(),selection-FILE_ROWS+1,selection));
  notice="";
}

static void extendRange(int row) { fileNavigate(row,1); }
