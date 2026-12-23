#include "ssd_format.h"
enum { SSD_LIST=1, SSD_SCAN, SSD_CONFIRM, SSD_WRITE, SSD_DONE, SSD_BUSY, SSD_ERROR };
static int ssdRequested, ssdStage, ssdCount, ssdChoice, ssdPercent;
static Drive *ssdTargets[DRIVE_LIMIT], ssdOriginal;
static L ssdRead;
static char ssdAnswer[8];

static int ssdEligible(Drive *d) {
  return d && d!=systemDrive && !d->failed && !driveOverflow &&
         (d->request==ahciIO || d->request==nvIO) &&
         d->sectors>=SSD_MIN && d->sectors<=(1ULL<<48);
}
static void ssdOpen(void) {
  ssdStage=SSD_LIST;
  ssdChoice=ssdCount=0;
  for (int i=0;i<DRIVE_LIMIT;i++)
    if (ssdEligible(drives+i)) ssdTargets[ssdCount++]=drives+i;
}
static void ssdKey(int k,char c) {
  if (ssdStage==SSD_WRITE) return;
  if (k==1) {
    if (ssdStage==SSD_LIST || ssdStage==SSD_DONE) ssdStage=0;
    else ssdOpen();
  } else if (ssdStage==SSD_LIST && ssdCount) {
    if (k==72 && ssdChoice) --ssdChoice;
    if (k==80 && ssdChoice+1<ssdCount) ++ssdChoice;
    if (k==28) {
      ssdOriginal=*ssdTargets[ssdChoice];
      ssdRead=ssdPercent=0;
      ssdAnswer[0]=0;
      ssdStage=SSD_SCAN;
    }
  } else if (ssdStage==SSD_CONFIRM) {
    int n=length(ssdAnswer);
    if (c>='a' && c<='z') c-=32;
    if (k==14 && n) ssdAnswer[n-1]=0;
    if (c>='A' && c<='Z' && n<7) {
      ssdAnswer[n]=c;
      ssdAnswer[n+1]=0;
    }
    if (k==28 && eq(ssdAnswer,"INSTALL")) ssdStage=SSD_WRITE;
  } else if (k==28 && ssdStage==SSD_DONE) machinePower(1);
  else if (k==28 && (ssdStage==SSD_BUSY || ssdStage==SSD_ERROR)) ssdOpen();
}

// Yield between scan chunks for input and cancellation. Never write from
// the scanning state. A separate key event must confirm the selected target.
static int ssdTick(void) {
  static L buf[131072];
  static int pending;
  if (ssdStage!=SSD_SCAN && ssdStage!=SSD_WRITE) return 0;
  Drive *d=ssdTargets[ssdChoice];
  if (!ssdEligible(d) || ssdOriginal.context!=d->context ||
      ssdOriginal.sectors!=d->sectors || ssdOriginal.request!=d->request ||
      memcmp(ssdOriginal.serial,d->serial,20)) {
    ssdStage=SSD_ERROR;
    return 1;
  }
  if (ssdStage==SSD_WRITE) {
    if (!pending) { pending=1; return 1; }
    pending=0;
    // Check the controller again after the user has confirmed. The cached
    // Drive fields alone would not reveal a device replaced on a SATA port.
    char serial[21]={0};
    L sectors=d->request==ahciIO ? ahciIdentify(d->context,serial) :
                                   nvIdentify(d->context,serial);
    if (sectors!=d->sectors || memcmp(serial,d->serial,20)) {
      d->failed=1;
      ssdStage=SSD_ERROR;
      return 1;
    }
    L seed=__builtin_readcyclecounter() ^ ((L)checksum(d->serial,20)<<32);
    ssdStage=ssdRead==d->sectors && eq(ssdAnswer,"INSTALL") &&
             ssdFormat(d,seed) ? SSD_DONE : SSD_ERROR;
    return 1;
  }
  L left=d->sectors-ssdRead;
  U n=left>2048 ? 2048 : (U)left;
  if (!blockIO(d,ssdRead,n,buf,0)) { ssdStage=SSD_ERROR; return 1; }
  for (U i=0;i<n*64;i++) if (buf[i]) { ssdStage=SSD_BUSY; return 1; }
  ssdRead+=n;
  int old=ssdPercent;
  ssdPercent=ssdRead*100/d->sectors;
  if (ssdRead==d->sectors) ssdStage=SSD_CONFIRM;
  return ssdPercent!=old;
}

static int ssdX(void) { return (W-760)/2; }
static int ssdY(void) { return (H-500)/2; }
static void ssdClick(void) {
  int x=ssdX(), y=ssdY();
  if (ssdStage==SSD_LIST)
    for (int i=0;i<4;i++) {
      int id=ssdChoice/4*4+i;
      if (id<ssdCount && hit(x+32,y+160+52*i,696,44)) { ssdChoice=id; return; }
    }
  if (hit(x+32,y+434,190,34)) ssdKey(1,0);
  if (hit(x+504,y+434,224,34)) ssdKey(28,0);
}
static void ssdLine(int x,int y,int i,int selected) {
  Drive *d=ssdTargets[i];
  U fg=selected ? ink : white;
  card(x,y,696,44,selected ? mint : light);
  txt(x+16,y+13,fg,num(i+1));
  txt(x+62,y+13,fg,d->request==nvIO ? "NVMe" : "SATA / AHCI");
  int end=txt(x+222,y+13,fg,decimal64(d->sectors/2048));
  txt(end,y+13,fg," MiB");
  txt(x+458,y+13,fg,d->serial);
}
static void ssdDraw(void) {
  int x=ssdX(),y=ssdY();
  static U colors[]={0,0x68aaf3,0x67d5e8,0xffcb50,0xe68c47,0x38d996,0xf26879,0xdb4757};
  U color=colors[ssdStage];
  char *action=0;
  box(0,0,W,H,0x0b1628);
  card(x,y,760,500,ink);
  box(x+32,y+32,8,54,color);
  txt(x+58,y+32,mint,"APERTUM OS    /    NATIVE 04");
  txt(x+58,y+64,white,"Установка на SSD    /    UEFI x86_64    /    AFS4");
  if (ssdStage==SSD_LIST) {
    txt(x+32,y+116,white,"Выберите диск стрелками вверх и вниз. Проверьте серийный номер.");
    if (!ssdCount) {
      txt(x+32,y+184,white,"Подходящих дисков нет. Нужен SATA AHCI или NVMe от 128 МиБ.");
      txt(x+32,y+222,white,"Поддерживаются логические секторы по 512 байт.");
    } else {
      for (int i=0;i<4;i++) {
        int id=ssdChoice/4*4+i;
        if (id<ssdCount) ssdLine(x+32,y+160+i*52,id,id==ssdChoice);
      }
      action="Enter   Проверить";
    }
    txt(x+32,y+382,muted,"Подходит только полностью нулевой диск. Проверка без записи.");
  } else {
    ssdLine(x+32,y+122,ssdChoice,0);
    if (ssdStage==SSD_SCAN) {
      txt(x+32,y+208,white,"Проверка всех секторов. На диск ничего не записано.");
      box(x+32,y+264,696,12,light);
      box(x+32,y+264,696*ssdPercent/100,12,color);
      int end=txt(x+32,y+302,white,num(ssdPercent));
      txt(end,y+302,white,"%");
    } else if (ssdStage==SSD_CONFIRM) {
      txt(x+32,y+198,white,"Весь диск будет размечен. Отмена после начала записи невозможна.");
      txt(x+32,y+236,white,"GPT    /    EFI FAT32 64 МиБ    /    AFS4 на оставшемся месте");
      txt(x+32,y+290,white,"Для установки введите INSTALL и нажмите Enter.");
      card(x+32,y+332,220,44,light);
      txt(x+48,y+344,white,ssdAnswer);
      if (eq(ssdAnswer,"INSTALL")) action="Enter   Установить";
    } else if (ssdStage==SSD_WRITE) {
      txt(x+32,y+208,white,"Запись и сверка данных. Оставьте питание включённым.");
    } else if (ssdStage==SSD_DONE) {
      txt(x+32,y+208,white,"Установка завершена. Записанные блоки проверены.");
      txt(x+32,y+252,white,"Выключите компьютер и извлеките установочный носитель.");
      txt(x+32,y+290,white,"При включении выберите этот SSD в меню UEFI.");
      action="Enter   Выключить";
    } else {
      txt(x+32,y+208,white,ssdStage==SSD_BUSY ? "Обнаружены данные. Установка заблокирована." :
          "Ошибка устройства или проверки. Установка прервана.");
      txt(x+32,y+254,white,ssdStage==SSD_BUSY || ssdPercent<100 ?
          "На диск ничего не записано." : "На диске может быть незавершённая установка.");
      action="Enter   К дискам";
    }
  }
  if (ssdStage!=SSD_WRITE) button(x+32,y+434,190,
    ssdStage==SSD_LIST || ssdStage==SSD_DONE ? "Esc   В Live" : "Esc   Назад",0);
  if (action) button(x+504,y+434,224,action,1);
}
