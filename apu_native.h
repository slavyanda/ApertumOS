// The firmware caller is gone before this code is reached. All runtime
// transfers use the native controller selected by the AFS4 mount.
#ifdef APERTUM_LIVE
static int profileTrial(void) { return 0; }
static void apuCommand(char *input) {
  (void)input;
  logline("Updates require an installed AFS4 system");
}
#else
#include "apu_boot.h"
static int apuDiskIO(void *context,U at,U count,void *data,int write) {
  Drive *d=context;
  if (d!=systemDrive || !d || !count || at>=ESP_SIZE || count>ESP_SIZE-at) return 0;
  if (write && !((count==1 && (at==APU_STATE || at==APU_STATE+64)) ||
                 (count<=APU_CLUSTERS && (at==APU_SLOT1 || at==APU_SLOT2)))) return 0;
  return blockIO(d,ESP_START+at,count,data,write);
}
static U apuReadUSB(void) {
  FatDisk volume={0},candidate;
  for (U j=0;j<DRIVE_LIMIT;j++)
    if (fatOpen(&candidate,drives+j)) {
      if (volume.disk) return 0;
      volume=candidate;
    }
  FatFile f={0};
  if (!volume.disk || !fatFind(&volume,(const B *)"APERTUM UPD",&f) ||
      !f.found || f.size<APU_MIN || f.size>APU_LIMIT) return 0;
  U cluster=f.first,left=(f.size+511)/512,offset=0;
  while (left) {
    U n=left<volume.per?left:volume.per;
    U next=fatNext(&volume,cluster);
    while (n<left && n<256 && next==cluster+n/volume.per) {
      next=fatNext(&volume,next);
      n+=left-n<volume.per?left-n:volume.per;
    }
    if (!next || (next>=FAT_EOC)!=(n==left) ||
        !blockIO(volume.disk,fatSector(&volume,cluster),n,apuImage+offset,0)) return 0;
    offset+=n*512;
    left-=n;
    cluster=next;
  }
  return f.size;
}
static void apuStatus(ApuJournal *j) {
  logline("Apertum APU1 / AFS4");
  logCount("Running bank    ",apuRun.slot);
  logCount("Running revision ",apuRun.revision);
  logCount("Confirmed bank  ",j->active);
  logCount("Previous bank   ",j->previous);
  logCount("Candidate bank  ",j->pending);
  logCount("Highest revision ",j->peak);
  if (j->trial) logline("Trial on next boot");
  else if (apuRun.trial && apuRun.slot==j->pending) logline("Trial / update confirm to keep");
  else if (apuRun.slot==j->active) logline("Stable");
  else logline("Fallback or reboot pending");
}
static int apuSystemStore(ApuStore *s) {
  return mounted && !ioError && afs4 && !ambiguousVolume && systemDrive &&
         apuRun.tag==APU_HANDOFF && !streamActive() && apuOpen(s,apuDiskIO,systemDrive) &&
         apuRun.serial==s->current.serial && blockIO(systemDrive,1,1,apuSector,0) &&
         apsGet(apuSector+56)==apuRun.serial;
}
static int profileTrial(void) {
  // A rollback, trial or a newly confirmed image can change the next boot.
  // Never migrate a disk in the middle of that transaction.
  if (!afs4 || apuRun.tag!=APU_HANDOFF) return 0;
  ApuStore s;
  return apuRun.trial || !apuSystemStore(&s) || s.current.trial ||
         apuRun.slot!=s.current.active || apuRun.generation!=s.current.generation;
}
static int apuCompatible(U bytes) {
  return fs.profiles.tag!=PROFILE_WIDE || (bytes>=APU_MIN && bytes<=APU_LIMIT &&
         (apuFeatures(apuImage,bytes-APU_TRAILER)&APU_AID2));
}
static int apuCompatibleBank(ApuStore *s,U slot) {
  if (fs.profiles.tag!=PROFILE_WIDE) return 1;
  if (slot) return apuLoad(s,slot) && apuCompatible(s->current.banks[slot-1].bytes);
  // Slot zero is the original EFI, outside the two signed banks. apuOpen
  // has just verified its fixed starting sector and contiguous FAT chain.
  if (!apuReadSector(s,APU_DATA+2)) return 0;
  U bytes=apsGet(apuSector+92);
  return bytes>=4096 && bytes<=(APU_CLUSTERS-5)*512 &&
         s->io(s->context,APU_DATA+3,(bytes+511)/512,apuImage,0) &&
         (apuFeatures(apuImage,bytes)&APU_AID2);
}
static void apuCommand(char *input) {
  char *t=input;
  word(&t);
  char *cmd=word(&t),*arg=word(&t);
  int status=!*cmd || eq(cmd,"status");
  if (!status && !svcAdmin()) { logline("Administrator required");return; }
  if (streamActive()) { logline("Wait for the file transfer");return; }
  ApuStore s;
  if (!apuSystemStore(&s)) {
    logline("No matching APU1 boot volume");
    return;
  }
  if (status) { apuStatus(&s.current);return; }
  if (eq(cmd,"key")) {
    if (s.current.peak) apsPrintKey(s.current.key);
    else logline("System publisher not enrolled");
    return;
  }
  if (*t || (*arg && !eq(cmd,"try"))) { logline("Unexpected argument");return; }
  if (eq(cmd,"check")) {
    U n=apuReadUSB();
    ApuBank b;
    if (!n || !apuVerify(n,0,&b)) { logline("No valid APERTUM.UPD on USB");return; }
    B pin[32];
    publisherDigest(apuImage+n-512,pin);
    logline("System publisher SHA-256");
    apsPrintKey(pin);
    logCount("USB revision    ",b.revision);
    if (!apuCompatible(n)) logline("This image lacks AID2 profile support");
    else if (!s.current.peak) logline("Valid signature / confirm key offline");
    else if (__timingsafe_bcmp(pin,s.current.key,32)) logline("Wrong system publisher");
    else logline(b.revision>s.current.peak?"Update available":"Old or current revision");
    return;
  }
  if (apuRun.generation!=s.current.generation) {
    logline("Restart before another update operation");
    return;
  }
  int ok=0;
  if (!syncVolume()) { logline("Disk error");return; }
  if (eq(cmd,"try")) {
    if (apuRun.trial || apuRun.slot!=s.current.active) {
      logline("Start the confirmed system first");
      return;
    }
    B pin[32];
    if (*arg) {
      if (!apsHex(arg,pin)) { logline("Use the full publisher SHA-256");return; }
    } else if (s.current.peak) memcpy(pin,s.current.key,32);
    else { logline("Use update try PUBLISHER_SHA256");return; }
    U n=apuReadUSB();
    if (n && !apuCompatible(n)) { logline("This image lacks AID2 profile support");return; }
    ok=n && apuStage(&s,n,pin);
  } else if (eq(cmd,"confirm")) {
    if (apuRun.trial && apuConfirm(&s,apuRun.slot,apuRun.generation))
      logline("System update confirmed");
    else logline("Confirmation refused");
    return;
  } else if (eq(cmd,"rollback")) {
    if (!apuRun.trial && !apuCompatibleBank(&s,s.current.previous)) {
      logline("Cannot verify AID2 support for rollback");
      return;
    }
    if (!apuRun.trial) ok=apuRollback(&s);
  } else if (eq(cmd,"retry")) {
    if (!apuRun.trial && apuRun.slot==s.current.active && s.current.pending &&
        apuCompatibleBank(&s,s.current.pending)) ok=apuRetry(&s);
  } else {
    logline("update status | key | check | try [PIN]");
    logline("update confirm | retry | rollback");
    return;
  }
  logline(ok?"Restart to activate":"Update rejected");
}
#endif

// Settings reads the ESP on entry or an explicit action, never during paint.
#ifdef APERTUM_LIVE
static void apuPanelAction(int action) { (void)action; }
static void apuPanelReset(void) {}
static void apuPanelClick(int x,int y) { (void)x;(void)y; }
static void apuPanelDraw(int x,int y) {
  settingRow(x,y+48,"Пробный запуск с USB или ISO","Обновления доступны после установки",-1);
  txt(x,y+132,muted,"В Live изменения хранятся в памяти.");
  txt(x,y+158,muted,"Сохраните файлы до перезапуска.");
}
#else
static struct {
  char *mode,*detail;
  U stable,usbRevision;
  int enabled,canConfirm;
} apuPanel;
static void apuPanelReset(void) { memset(&apuPanel,0,sizeof apuPanel); }
static void apuPanelAction(int action) {
  apuPanelReset();
  ApuStore s;
  if (!apuSystemStore(&s)) {
    apuPanel.mode=streamActive()?"Передача файлов":"Нужна установка AFS4 с APU1";
    apuPanel.detail=streamActive()?"Дождитесь завершения операции":"Банки обновления недоступны";
    return;
  }
  ApuJournal *j=&s.current;
  apuPanel.enabled=1;
  apuPanel.stable=j->active;
  apuPanel.canConfirm=apuRun.trial && !j->trial && apuRun.slot==j->pending &&
                      apuRun.generation==j->generation && svcAdmin();
  apuPanel.mode=j->trial?"Назначен пробный запуск":
                apuRun.trial && apuRun.slot==j->pending?"Пробная версия":
                apuRun.slot==j->active?"Подтверждённая версия":"Резервная версия";
  apuPanel.detail=apuPanel.canConfirm?"Перезапуск без подтверждения отменит пробу":
                  j->trial?"Перезагрузите компьютер":
                  j->peak?"Системный ключ закреплён":"Системный ключ ещё не задан";
  if (!action || !svcAdmin()) return;
  if (action==2 && apuPanel.canConfirm) {
    if (syncVolume() && apuConfirm(&s,apuRun.slot,apuRun.generation)) {
      apuPanelAction(0);
      apuPanel.detail="Обновление подтверждено";
    } else apuPanel.detail="Не удалось подтвердить обновление";
  } else if (action==1) {
    U n=apuReadUSB();
    ApuBank b;
    if (!n || !apuVerify(n,0,&b)) {
      apuPanel.detail="На USB нет подходящего APERTUM.UPD";
      return;
    }
    apuPanel.usbRevision=b.revision;
    B key[32];
    publisherDigest(apuImage+n-512,key);
    apuPanel.detail=!apuCompatible(n)?"Эта версия не поддерживает AID2":
                    !j->peak?"Сверьте ключ издателя в F4 / update check":
                    __timingsafe_bcmp(key,j->key,32)?"Издатель не совпадает с доверенным":
                    b.revision>j->peak?"Доступна новая подписанная версия":"Версия уже использовалась";
  }
}
static void apuPanelDraw(int x,int y) {
  settingRow(x,y+48,apuPanel.mode?apuPanel.mode:"Состояние системы",
             apuPanel.detail?apuPanel.detail:"Обновите сведения",-1);
  if (apuPanel.enabled) {
    int u=txt(x,y+124,muted,"Текущий банк   ");
    u=txt(u,y+124,white,num(apuRun.slot));
    u=txt(u,y+124,muted,"     Подтверждён   ");
    txt(u,y+124,white,num(apuPanel.stable));
    u=txt(x,y+150,muted,"Ревизия   ");
    txt(u,y+150,white,num(apuRun.revision));
    if (apuPanel.usbRevision) {
      u=txt(x+212,y+150,muted,"USB   ");
      txt(u,y+150,white,num(apuPanel.usbRevision));
    }
  }
  button(x,y+187,192,"Обновить статус",0);
  if (apuPanel.enabled && svcAdmin()) {
    button(x+202,y+187,208,"Проверить USB",0);
    if (apuPanel.canConfirm) button(x,y+238,410,"Подтвердить текущую версию",1);
    else {
      txt(x,y+245,muted,"Образ APERTUM.UPD в корне FAT32");
      txt(x,y+271,muted,"Установка через F4 / update try");
    }
  } else if (apuPanel.enabled) txt(x,y+245,muted,"Управление доступно администратору.");
}
static void apuPanelClick(int x,int y) {
  if (hit(x,y+187,192,34)) apuPanelAction(0);
  else if (apuPanel.enabled && svcAdmin()) {
    if (hit(x+202,y+187,208,34)) apuPanelAction(1);
    else if (apuPanel.canConfirm && hit(x,y+238,410,34)) apuPanelAction(2);
  }
}
#endif
