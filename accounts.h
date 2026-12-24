// Passwords are accepted only in the modal keyboard path, never as commands.
// Reuse the PBKDF2 implementation used by the one-session lock.
static int sessionSaved(int uid);
static int sessionRestore(void);
static int sessionSuspend(void);
static void sessionInputReset(void);
enum { AUTH_LOGIN=1, AUTH_NEW, AUTH_CONFIRM, AUTH_OLD };
static int accountPrompt, targetUid;
static char targetName[16];
static U enrollmentSalt[4];
static U failures[PROFILE_COUNT];
static L retryAt[PROFILE_COUNT];

static void clearPrompt(void) {
  eraseSecret(input,sizeof input);
  eraseSecret(first,sizeof first);
  plen=firstlen=0;
  error="";
}

static void bindLock(void) {
  clearPrompt();
  if (profiled()) {
    Account *a=&fs.profiles.user[currentUid];
    memcpy(salt,a->salt,sizeof salt);
    memcpy(pass,a->verifier,32);
    passlen=1;
  }
  accountPrompt=lock=0;
}

static void accountLogout(void) {
  sessionInputReset();
  clearPrompt();
  currentUid=-1;
  targetUid=0;
  lock=3;
  accountPrompt=AUTH_LOGIN;
  passlen=0;
  eraseSecret(pass,sizeof pass);
  eraseSecret(salt,sizeof salt);
  resetSearch();
  memset(events,0,sizeof events);
  memset(artName,0,sizeof artName);
  memset(priorCanvas,0,sizeof priorCanvas);
  memset(typed,0,sizeof typed);
  memset(&fileClipboard,0,sizeof fileClipboard);
  memset(&browser,0,sizeof browser);
  memset(focusList,0,sizeof focusList);
  notice="";
  selection=trashView=items=file=pos=unread=popup=menu=desktopMode=0;
  cwd=ROOT;
  // The committed index and credentials remain kernel-only. The next view
  // is reconstructed from verified disk bytes on successful login.
  for (int i=0;i<COUNT;i++)
    if (nodes[i].type && nodes[i].type!=DIR) memset(files[i],0,CAP);
  memset(nodes,0,sizeof nodes);
  nodes[0].parent=ROOT;
}

static int accountLogin(void) {
  if (!selectProfile(targetUid)) return 0;
  file=hidden(fs.current) ? 0 : fs.current;
  pos=length(files[file]);
  speed=fs.speed;
  ru=fs.ru;
  palette=manualPalette=fs.palette%3;
  autoTheme=0;
  background=fs.background%3;
  theme=fs.theme;
  solid=safeBoot || (fs.solid&1);
  still=safeBoot || (fs.still&1);
  colors();
  accent[0]=mint;
  landscape();
  browserClose();
  bindLock();
  if (!currentUid) imports();
  listDir();
  if (sessionRestore()) {
    notify("Сеанс возобновлён");
    return 1;
  }
  notify(currentUid ? "Личный профиль открыт" : "Сеанс администратора");
  return 1;
}

static int profileTrial(void);
// Directory and role changes are committed through the same two generation
// path as a password change. A failed first write keeps the previous view.
static int saveDirectory(void) {
  if (!syncVolume()) {
    fs.profiles=lastFs.profiles;
    return 0;
  }
  mirrorProfile=1;
  int ok=syncVolume();
  mirrorProfile=0;
  if (!ok) logline("Warning! Second credential copy failed. Check disk.");
  return 1;
}

static int accountAdmin(char *s) {
  if (!profiled()) return 0;
  if (eq(s,"users capacity")) {
    logCount("Profile capacity  ",profileCapacity(&fs.profiles));
    logline(fs.profiles.tag==PROFILE_WIDE?"AID2 extended profiles":"Four-user format / users expand for details");
    return 1;
  }
  if (eq(s,"users expand") || eq(s,"users expand confirm")) {
    if (fs.profiles.tag==PROFILE_WIDE) { logline("Already using AID2");return 1; }
    if (profileTrial()) { logline("Confirm the trial and reboot before migration");return 1; }
    if (eq(s,"users expand")) {
      logline("AID2 enables 32 profiles, access controls and quotas.");
      logline("Back up first. Older kernels cannot open this volume.");
      logline("One-way migration. Type users expand confirm to continue.");
    } else if (!syncVolume()) logline("Storage error");
    else {
      fs.profiles.tag=PROFILE_WIDE;
      logline(saveDirectory()?"AID2 enabled / 32 profiles":"Directory update failed");
    }
    return 1;
  }
  if (!starts((B *)s,"users disable ") && !starts((B *)s,"users enable ") &&
      !starts((B *)s,"users quota ") && !starts((B *)s,"users storage ")) return 0;
  char text[LINE];
  copy(text,s+6);
  char *t=text,*op=word(&t),*name=word(&t),*value=word(&t);
  int quota=eq(op,"quota"), storage=eq(op,"storage");
  int uid=1;
  while (uid<PROFILE_COUNT && !eq(name,fs.profiles.user[uid].name)) ++uid;
  if (!*name || uid==PROFILE_COUNT || *t || (!quota && !storage && *value)) {
    logline("Specify an existing standard user");
    return 1;
  }
  if (!syncVolume()) { logline("Storage error");return 1; }
  int n=0;
  for (int j=1;j<INBOX;j++) if (ownerOf(&lastFs.profiles,j)==(U)uid) ++n;
  if (storage && !afs4) { logline("Large files require AFS4");return 1; }
  if (storage && !*value) {
    a4Log("Large file bytes  ",a4StreamUsed(uid));
    a4Log("Limit MiB         ",fs.profiles.streamMiB[uid]);
    return 1;
  }
  if (quota && !*value) {
    logCount("Used entries    ",n);
    logCount("Maximum entries ",profileLimit(&fs.profiles,uid));
    return 1;
  }
  if (fs.profiles.tag!=PROFILE_WIDE) { logline("AID2 required / users expand");return 1; }
  if (storage) {
    int limit=decimal(value);
    if (limit<0 || (L)limit>(a4Top(systemDrive->sectors)-A4_START)/2048 ||
        ((L)limit<<20)<a4StreamUsed(uid)) {
      logline("Limit must cover usage and fit the AFS4 data area");
      return 1;
    }
    fs.profiles.streamMiB[uid]=limit;
  } else if (quota) {
    int limit=decimal(value);
    if (limit<n || limit>INBOX || limit<=0) {
      logline("Limit must cover current usage and fit the volume");
      return 1;
    }
    fs.profiles.quota[uid]=limit;
  } else fs.profiles.disabled[uid]=eq(op,"disable");
  int ok=saveDirectory();
  if (ok && fs.profiles.disabled[uid]) flowDropUser(uid);
  logline(ok?"Directory updated":"Directory update failed");
  return 1;
}

static int saveAccount(B *digest) {
  if (!syncVolume()) return 0;
  if (!profiled()) {
    memset(&fs.profiles,0,sizeof fs.profiles);
    fs.profiles.tag=PROFILE_TAG;
  }
  Account *a=&fs.profiles.user[targetUid];
  if (targetUid && !a->name[0]) {
    int i=1;
    while (i<INBOX && (nodes[i].type || privateSlot(i))) ++i;
    if (i==INBOX) return 0;
    fs.profiles.home[targetUid-1]=(Home){.note=i};
  }
  copy(a->name,targetName);
  memcpy(a->salt,enrollmentSalt,sizeof enrollmentSalt);
  memcpy(a->verifier,digest,32);
  return saveDirectory();
}

static int accountCommand(char *s) {
  if (eq(s,"switch") || eq(s,"switchuser")) {
    if (!profiled()) logline("Set administrator password with users init NAME");
    else if (streamActive()) logline("Wait for I/O or use io cancel");
    else {
      cursor=0;
      line[0]=0;
      if (!sessionSuspend()) logline("Cannot suspend / check disk and memory");
    }
    return 1;
  }
  if (eq(s,"quota")) {
    if (!profiled() || currentUid<=0) logline("Administrator / shared free space");
    else {
      U used=1;
      for (int i=1;i<INBOX;i++) used+=!!nodes[i].type;
      a4Log("Entries used      ",used);
      a4Log("Entry limit       ",profileLimit(&fs.profiles,currentUid));
      if (afs4) {
        a4Log("Large file bytes  ",a4StreamUsed(currentUid));
        a4Log("Limit MiB         ",fs.profiles.streamMiB[currentUid]);
      }
    }
    return 1;
  }
  if (eq(s,"users") || eq(s,"users list")) {
    if (!profiled()) logline("Set administrator password with users init NAME");
    for (int i=0;i<PROFILE_COUNT && profiled();i++) {
      Account *a=&fs.profiles.user[i];
      if (!a->name[0]) continue;
      char row[48];
      copy(row,i ? "User   " : "Admin  ");
      copy(row+length(row),a->name);
      if (i==currentUid) copy(row+length(row),"  *");
      else if (fs.profiles.disabled[i]) copy(row+length(row),"  disabled");
      else if (sessionSaved(i)) copy(row+length(row),"  suspended");
      logline(row);
    }
    return 1;
  }
  int change=eq(s,"passwd");
  if (!change && !starts((B *)s,"users ")) return 0;
  if (!mounted || ioError) { logline("Healthy volume required"); return 1; }
  if (change && profiled()) {
    targetUid=currentUid;
    copy(targetName,fs.profiles.user[currentUid].name);
    accountPrompt=AUTH_OLD;
  } else {
    if (!svcAdmin()) { logline("Administrator required"); return 1; }
    if (!change && accountAdmin(s)) return 1;
    char *prefix=profiled() ? "users add " : "users init ";
    char *name=s+length(prefix);
    if (!starts((B *)s,prefix) || !validLogin(name)) {
      logline("users init NAME | users add NAME | passwd");
      logline("Use 1-15 lowercase letters, digits, - or _");
      return 1;
    }
    int limit=profileCapacity(&fs.profiles);
    for (targetUid=0;targetUid<limit;targetUid++) {
      char *used=fs.profiles.user[targetUid].name;
      if (!profiled() || !*used) break;
      if (eq(used,name)) { logline("Name taken"); return 1; }
    }
    if (targetUid>=limit) {
      if (limit==4) logline("Use users expand for up to 32 profiles");
      logline("Account limit reached");
      return 1;
    }
    copy(targetName,name);
    accountPrompt=AUTH_NEW;
  }
  lock=3;
  clearPrompt();
  return 1;
}

static int accountKey(int k,char c) {
  if (!accountPrompt && !profiled()) return 0;
  // A locked workstation defaults to the current identity. F2 suspends
  // the session. Every return, including to the same user, authenticates.
  int mode=accountPrompt;
  if (!mode) targetUid=currentUid;
  if (!mode && k==60) {
    clearPrompt();
    if (!sessionSuspend()) error="Не удалось сменить пользователя. Проверьте ввод-вывод.";
    return 1;
  }
  if (mode==AUTH_LOGIN && (k==15 || k==72 || k==80)) {
    do targetUid=(targetUid+(k==72 ? PROFILE_COUNT-1 : 1))%PROFILE_COUNT;
    while (!fs.profiles.user[targetUid].name[0]);
    clearPrompt();
    return 1;
  }
  if (k==1 && mode>=AUTH_NEW) { bindLock(); return 1; }
  if (k==14 && plen) { input[--plen]=0; error=""; }
  if (c) {
    if (plen==32) { error="Максимум 32 символа"; return 1; }
    input[plen++]=c;
    error="";
  }
  if (k!=28) return 1;
  if (mode==AUTH_LOGIN && fs.profiles.disabled[targetUid]) {
    clearPrompt();
    error="Учётная запись отключена администратором";
    return 1;
  }
  if (runtimeClock<retryAt[targetUid]) {
    clearPrompt();
    error="Подождите перед повторной попыткой";
    return 1;
  }
  int nonspace=0;
  for (int i=0;i<plen;i++) nonspace|=input[i]!=' ';
  if (plen<8 || !nonspace) { error="Введите от 8 до 32 символов"; return 1; }
  Account *a=&fs.profiles.user[targetUid];
  if (mode==AUTH_NEW) {
    for (int j=0;j<4;j++) if (!(enrollmentSalt[j]=randomWord())) {
      clearPrompt();
      error="Требуется RDRAND. Esc для отмены";
      return 1;
    }
  }
  B digest[32];
  deriveSalted(input,plen,digest,(mode==AUTH_NEW || mode==AUTH_CONFIRM) ? enrollmentSalt : a->salt);
  eraseSecret(input,sizeof input);
  plen=0;
  error="";
  if (mode==AUTH_NEW) {
    memcpy(first,digest,32);
    accountPrompt=AUTH_CONFIRM;
  } else if (mode==AUTH_CONFIRM) {
    if (!sameSecret(first,digest)) error="Пароли не совпадают";
    else if (!saveAccount(digest)) error="Ошибка записи или нет свободного места";
    else {
      failures[targetUid]=0;
      bindLock();
      logline(liveMode ? "Account saved in RAM until reboot" : "Account saved on disk");
    }
  } else if (!sameSecret(a->verifier,digest)) {
    if (failures[targetUid]<6) ++failures[targetUid];
    retryAt[targetUid]=runtimeClock+(25u<<failures[targetUid]);
    error="Неверный пароль";
  } else {
    failures[targetUid]=0;
    if (mode==AUTH_OLD) accountPrompt=AUTH_NEW;
    else if (mode==AUTH_LOGIN) {
      if (!accountLogin()) error="Не удалось проверить данные профиля";
    } else bindLock();
  }
  eraseSecret(digest,sizeof digest);
  return 1;
}

// Authentication remains modal. A click may choose a public identity or
// submit the current button, never dispatch into the obscured desktop.
static void accountChoices(int click) {
  int count=0;
  for (int i=0;i<PROFILE_COUNT;i++) if (fs.profiles.user[i].name[0]) ++count;
  if (count<2) return;
  int first=(targetUid/4)*4, y=((int)H-370)/2+392;
  int x=((int)W-min(count,4)*188+10)/2;
  if (count>4) {
    for (int j=0;j<2;j++) {
      int pos=j?x+752:x-62;
      if (click && hit(pos,y+22,52,34)) {
        int base=(first+(j?4:PROFILE_COUNT-4))%PROFILE_COUNT;
        while (!fs.profiles.user[base].name[0]) base=(base+(j?1:PROFILE_COUNT-1))%PROFILE_COUNT;
        targetUid=base;
        clearPrompt();
        return;
      }
      if (!click) button(pos,y+22,52,j?">":"<",0);
    }
  }
  for (int i=first;i<first+4;i++) {
    char *name=fs.profiles.user[i].name;
    if (!name[0]) continue;
    if (click) {
      if (hit(x,y,178,78)) {
        if (targetUid!=i) clearPrompt();
        targetUid=i;
        return;
      }
    } else {
      surface(x,y,178,78,i==targetUid?light:ink,1);
      if (i==targetUid) box(x+15,y+70,148,3,mint);
      txt(x+16,y+12,white,name);
      uiText(x+16,y+38,fs.profiles.disabled[i]?(palette?0xffb5a3:0xad281a):sessionSaved(i)?mint:muted,
             fs.profiles.disabled[i]?"Отключена":sessionSaved(i)?"Сеанс на паузе":i?"Пользователь":"Администратор");
    }
    x+=188;
  }
}
static void accountClick(void) {
  int x=(W-560)/2, y=(H-370)/2;
  if (accountPrompt) {
    if (hit(x+352,y+264,174,34)) accountKey(28,0);
    else if (accountPrompt==AUTH_LOGIN) accountChoices(1);
    else if (hit(x+34,y+264,160,34)) accountKey(1,0);
    return;
  }
  if (profiled() && lock==3) {
    if (hit(midX+232,midY+466,268,34)) accountKey(60,0);
    else if (hit(midX+612,midY+466,176,34)) accountKey(28,0);
  }
}
static void drawAccount(void) {
  int x=(W-560)/2, y=(H-370)/2;
  int login=accountPrompt==AUTH_LOGIN;
  surface(x,y,560,370,ink,1);
  txt(x+34,y+26,mint,login ? "APERTUM    /    ВХОД" :
      accountPrompt==AUTH_OLD ? "ТЕКУЩИЙ ПАРОЛЬ" :
      accountPrompt==AUTH_NEW ? "НОВЫЙ ПАРОЛЬ" : "ПОВТОРИТЕ ПАРОЛЬ");
  text(x+34,y+66,white,login ? fs.profiles.user[targetUid].name : targetName,2);
  txt(x+34,y+118,muted,targetUid ? "Пользователь" : "Администратор");
  if (login && fs.profiles.disabled[targetUid]) txt(x+272,y+118,(palette?0xffb5a3:0xad281a),"Вход отключён");
  else if (login && sessionSaved(targetUid)) txt(x+272,y+118,mint,"Сеанс на паузе");
  card(x+34,y+153,492,50,light);
  for (int i=0;i<plen;i++) txt(x+50+i*12,y+170,white,"*");
  box(x+50+plen*12,y+169,2,20,mint);
  txt(x+34,y+221,error[0] ? (palette?0xffb5a3:0xad281a) : muted,error[0] ? error : "EN    8-32 символа    Enter для подтверждения");
  if (login) {
    txt(x+34,y+272,white,"Tab   Выбрать учётную запись");
    accountChoices(0);
  } else button(x+34,y+264,160,"Esc   Отмена",0);
  button(x+352,y+264,174,login?"Войти":"Подтвердить",1);
  txt(x+34,y+315,muted,liveMode ? "Live    Профили хранятся до перезагрузки" :
      "Личные файлы и настройки хранятся на диске");
}

// Both Settings and Win+R use the same permission checks as the terminal.
enum { ACCOUNT_PANEL=21 };
static char newLogin[16], *profileHint;
static int accountFirst;
static void accountsOpen(void) {
  accountFirst=currentUid>0?currentUid/4*4:0;
  popup=ACCOUNT_PANEL;
  menu=0;
  newLogin[0]=0;
  profileHint="";
}

static void addProfile(void) {
  if (!svcAdmin()) return;
  if (!validLogin(newLogin)) {
    profileHint="Начните с буквы a-z. Далее допустимы a-z, 0-9, _ и -";
    return;
  }
  if (profiled()) for (int u=0;u<PROFILE_COUNT;u++) {
    if (eq(fs.profiles.user[u].name,newLogin)) {
      profileHint="Это имя уже занято";
      return;
    }
  }
  char cmd[32];
  copy(cmd,profiled() ? "users add " : "users init ");
  copy(cmd+length(cmd),newLogin);
  accountCommand(cmd);
  if (lock) popup=0;
  else profileHint="Проверьте состояние диска и число профилей";
}

static void accountsKey(int k,char c) {
  int n=length(newLogin);
  if (!svcAdmin()) return;
  if (k==28) { addProfile(); return; }
  if (k==14 && n) newLogin[n-1]=0;
  if (c>='A' && c<='Z') c+='a'-'A';
  if (n<15 && c) { newLogin[n]=c; newLogin[n+1]=0; }
  profileHint="";
}

static void accountsPanel(int click) {
  int x=(W-660)/2, y=(dockY-496)/2;
  int enabled=profiled(), admin=svcAdmin();
  int capacity=profileCapacity(&fs.profiles);
  int add=admin && (!enabled || !fs.profiles.user[capacity-1].name[0]);
  int back=accountFirst>0;
  int next=enabled && accountFirst+4<capacity && fs.profiles.user[accountFirst+4].name[0];
  if (click) {
    if (!hit(x,y,660,496) || hit(x+526,y+18,108,34)) popup=0;
    else if (back && hit(x+454,y+60,78,34)) accountFirst-=4;
    else if (next && hit(x+538,y+60,94,34)) accountFirst+=4;
    else if (enabled && hit(x+26,y+104,606,172)) {
      int uid=accountFirst+(my-y-104)/43;
      if (uid!=currentUid && fs.profiles.user[uid].name[0] && !fs.profiles.disabled[uid]) {
        if (sessionSuspend()) targetUid=uid;
        else profileHint="Проверьте диск и память";
      }
    }
    else if (add && hit(x+400,y+321,232,34)) addProfile();
    else if (enabled && hit(x+26,y+432,184,34)) {
      accountCommand("passwd");
      if (lock) popup=0;
      else profileHint="Проверьте состояние диска";
    } else if (enabled && hit(x+220,y+432,160,34)) {
      popup=0;
      modal(LOGOUT);
    } else if (enabled && hit(x+26,y+373,264,34)) {
      if (!sessionSuspend()) profileHint="Проверьте диск и память";
    } else if (hit(x+438,y+432,194,34)) serviceCommand("svc");
    return;
  }
  surface(x,y,660,496,panel,1);
  uiText(x+28,y+25,white,"Учётные записи");
  button(x+526,y+18,108,"Закрыть",0);
  txt(x+28,y+70,muted,liveMode ? "Live    Профили исчезнут после перезагрузки" :
      "Файлы каждого пользователя хранятся отдельно");
  if (enabled) {
    if (back) button(x+454,y+60,78,"Назад",0);
    if (next) button(x+538,y+60,94,"Дальше",0);
    for (int i=accountFirst;i<accountFirst+4;i++) {
      char *name=fs.profiles.user[i].name;
      if (!name[0]) continue;
      int v=y+104+(i-accountFirst)*43;
      card(x+26,v,606,38,currentUid==i ? light : ink);
      txt(x+42,v+10,white,name);
      uiText(x+238,v+9,muted,i ? "Пользователь" : "Администратор");
      if (currentUid==i) uiText(x+494,v+9,mint,"Ваш сеанс");
      else if (fs.profiles.disabled[i]) uiText(x+494,v+9,(palette?0xffb5a3:0xad281a),"Отключена");
      else if (sessionSaved(i)) uiText(x+494,v+9,muted,"На паузе");
    }
  } else {
    card(x+26,y+108,606,134,ink);
    uiText(x+44,y+126,white,"Создайте учётную запись администратора");
    uiText(x+44,y+164,muted,"Ваши файлы и приложения сохранятся в этом профиле.");
    uiText(x+44,y+195,muted,"Запомните пароль. Сброс пароля пока недоступен.");
  }
  if (add) {
    txt(x+28,y+290,muted,"Имя нового профиля    EN    до 15 символов");
    card(x+26,y+316,354,44,light);
    txt(x+42,y+329,white,newLogin);
    box(x+42+9*length(newLogin),y+329,2,18,mint);
    button(x+400,y+321,232,enabled ? "Добавить пользователя" : "Задать пароль",1);
  } else txt(x+28,y+304,muted,admin ? (capacity==4?"До 32 профилей    F4   users expand":"Создано 32 профиля") :
                   "Новые записи создаёт администратор");
  if (enabled) button(x+26,y+373,264,"Сменить пользователя",0);
  txt(x+(enabled?300:28),y+381,muted,clipName(profileHint,enabled?36:64));
  if (enabled) {
    button(x+26,y+432,184,"Сменить пароль",0);
    button(x+220,y+432,160,"Выйти",0);
  }
  button(x+438,y+432,194,"Службы",0);
}
