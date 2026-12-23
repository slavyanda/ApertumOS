// Shared by the native kernel and the firmware-hosted PC desktop.
// Absolute samples already use screen pixels and bypass relative acceleration.
static void pointerAt(int x, int y, int buttons) {
  mx = clamp(x, 0, W - 1);
  my = clamp(y, 0, H - 1);
  int b = buttons & 1, click = b && !(held & 1);
  int right = (buttons & 2) && !(held & 2);
  held = buttons;
  if (click || right) keyboard.winTap=deleting=0;
#ifdef APERTUM_INSTALLER
  if (ssdStage) { if (click) ssdClick(); return; }
#endif
  if (filePressed) {
    if (dialog || right) clearRange();
    else fileMotion(b);
    return;
  }
  if (drawing) {
    if (!lock && !dialog && !menu && !popup && front() == PAINT) {
      stroke();
      if (b)
        return;
    }
    drawing = 0;
  }
  if (!b)
    drag = sizing = -1;
  if (lock || dialog) {
    drag = sizing = -1;
    popup = 0;
    if (lock)
      return;
  }
  if (right && !dialog && !b) {
    popup=0;
    for (int i=0;i<APP_END;i++)
      if ((i<BUILTIN || win[i].active) && hit(226+i*DOCK_CELL,dockY,DOCK_CELL,64)) {
        dockContext(i);
        return;
      }
  }
  if (!dialog && click && popup==DOCK_ACTIONS) { dockMenu(1); return; }
  if (right && !dialog && !b && my >= 40 && my < dockY) {
    for (int i = 0; i < windowCount; i++) {
      Window t = win[i];
      if (t.shown && (t.full || hit(t.x, t.y, t.w, t.h)))
        return;
    }
    context();
    return;
  }
  if (!dialog && click && hit(W-193,H-58,68,42)) {
    menu = 0;
    popup = popup == 3 ? 0 : 3;
    return;
  }
  if (!dialog && click && popup == 3) {
    networkPanel(1);
    return;
  }
  if (!dialog && click && shellClick())
    return;
  if (sizing >= 0) {
    Window *t = &win[sizing];
    t->w = clamp(mx - t->x + dx, 640, W - t->x);
    t->h = clamp(my - t->y + dy, 420, dockY - t->y);
    return;
  }
  if (click && (dialog == TASKS || dialog == POWER) &&
      (my >= dockY || !hit(midX + (dialog == TASKS ? 163 : 263), midY + 144,
                           dialog == TASKS ? 698 : 498, 475))) {
    int previousDialog = dialog;
    modal(NONE);
    if ((previousDialog == TASKS && (W>=1140 && hit(W-290,H-49,86,34))) ||
        (previousDialog == POWER && hit(W-86,H-56,86,46)))
      return;
    if (my < dockY && my >= 40) {
      int a = front();
      if (a < 0)
        return;
      Window t = win[a];
      if (!hit(t.full ? 0 : t.x, t.full ? 40 : t.y, t.full ? W : t.w, 46))
        return;
    }
  }
  if (dialog) {
    if (click)
      dialogClick();
    return;
  }
  if (drag >= 0) {
    win[drag].x = clamp(mx - dx, 0, W - win[drag].w);
    win[drag].y = clamp(my - dy, 40, dockY - win[drag].h);
  }
  if (!click)
    return;
  if (hit(0,0,180,40)) { toggleMenu(); return; }
  if (hit(W-130,0,130,40)) { popup=popup==2?0:2;menu=0;unread=0;return; }
  if ((W>=1140 && hit(W-290,H-49,86,34))) {
    modal(TASKS);
    return;
  }
  if (hit(W-86,H-56,86,46)) {
    popup=2;menu=0;unread=0;
    return;
  }
  if (hit(8,H-60,212,56)) {
    toggleMenu();
    return;
  }
  for (int i = 0; i < APP_END; i++)
    if ((i < BUILTIN || win[i].active) &&
        hit(226 + DOCK_CELL * i, dockY, DOCK_CELL, 64)) {
      menu = 0;
      desktopMode = 0;
      if (win[i].shown && front() == i)
        win[i].shown = 0;
      else
        openLocal(i);
      return;
    }
  if (menu) {launcherClick(); return;}
  for (int j = windowCount - 1; j >= 0; j--) {
    int a = order[j];
    Window *t = win + a;
    if (!t->shown)
      continue;
    int u = t->full ? 0 : t->x, v = t->full ? 40 : t->y, w = t->full ? W : t->w,
        h = t->full ? workHeight : t->h;
    if (!hit(u, v, w, h))
      continue;
    a=promote(a);
    t=win+a;
    int focused=front()==a;
    openapp(a);
    // Title bar actions work on the first click even behind another window.
    if (!focused && my >= v + 46 && a != TERM) return;
    if (!t->full && hit(u + w - 22, v + h - 22, 22, 22)) {
      sizing = a;
      dx = u + w - mx;
      dy = v + h - my;
      return;
    }
    if (my < v + 46) {
      if (titleStrip(a,u,v,w,1)) return;
      if (mx >= u + w - 42)
        closeApp(a);
      else if (mx >= u + w - 84)
        t->full ^= 1;
      else if (mx >= u + w - 126)
        t->shown = 0;
      else if (!t->full) {
        drag = a;
        dx = mx - u;
        dy = my - v;
      }
      return;
    }
    u += 28;
    v += 66;
    if (a == NOTE) {
      noteWindow(u, v, w, h, 1);
      return;
    }
    if (a == TERM && hit(u+16,v+270+(termRows(h)-10)*26,548,26)) {
      int col = clamp((mx-u-16)/9,0,59);
      int p = tailStart(line,cursor,55);
      while (col-- && line[p]) p = step(line,p);
      cursor = p;
      return;
    }
#ifdef APERTUM_VM
    if (a == BROWSER)
      browserWindow(u, v, w, h, 1);
    else
#endif
    if (a != NOTE && a != TERM) {
      u += (w - 640) / 2;
      v += (h - 420) / 2;
    }
    if (a == CALC)
      calculator(u, v, 1);
    if (a == PAINT)
      paint(u, v, 1);
    if (a == VIEW)
      viewer(u, v, 1, w, h);
    if (a == GAMES)
      games(u, v, 1);
    if (a == HOME) {
      if (hit(u,v+282,175,34)) details^=1;
      if (!details) {
        for(int i=0;i<6;i++) if(hit(u+196*(i%3),v+102+79*(i/3),184,66)) openLocal(quick[i]);
        if(hit(u+390,v+282,186,34)) toggleMenu();
      }
    }
    if (a == FILES) {
      if(w>=800 && !form && pkgView<0){if(mx<u+80){placesPanel(u-80,v,1);return;} u+=80;}
      fileClick(u,v);
    }
    if (a == SET)
      settingsClick(u, v);
    if (a == TIMER) {
      if (hit(u, v + 130, 145, 34))
        running ^= 1;
      if (hit(u + 160, v + 130, 145, 34))
        elapsed = running = 0;
    }
    return;
  }
}
static void mouse(int x, int y, int buttons) {
  pointerAt(mx + x * speed, my + y * speed, buttons);
}

// Route wheel input only to the focused window under the pointer. No fake
// keystrokes: scrolling must not confirm dialogs, edit a name or reach A1.
static int pointerScroll(int rows) {
#ifdef APERTUM_INSTALLER
  if (ssdStage) {
    if (ssdStage==SSD_LIST && rows) ssdKey(rows>0 ? 72 : 80,0);
    return rows!=0;
  }
#endif
  if (rows && !held && !lock && dialog==TASKS) return taskScroll(rows);
  if (!rows || held || lock || dialog || menu || popup)
    return 0;
  int a = promote(front());
  if (a < 0)
    return 0;
  Window t = win[a];
  int height = t.full ? workHeight : t.h;
  if (!hit(t.full ? 0 : t.x, t.full ? 40 : t.y, t.full ? W : t.w, height))
    return 0;
  rows = clamp(rows, -12, 12);
  if (a == NOTE && note.picking) {
    noteMove(rows);
    return 1;
  }
  if (a == FILES && !form && pkgView < 0) {
    selection += rows;
    listDir();
    return 1;
  }
  if (a == TERM) {
    scrollRows = clamp(scrollRows - rows, 0, LOG_ROWS - termRows(height));
    return 1;
  }
#ifdef APERTUM_VM
  if (a == BROWSER) {
    for (int i = 0; i < (rows < 0 ? -rows : rows); i++)
      browserKey(rows < 0 ? 72 : 80, 0, 0, height);
    return 1;
  }
#endif
  return 0;
}
