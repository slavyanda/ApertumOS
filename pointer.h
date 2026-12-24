// Shared by the native kernel and the firmware-hosted PC desktop.
#ifdef APERTUM_NATIVE
#include "native_drag.h"
#endif
// Absolute samples already use screen pixels and bypass relative acceleration.
static void pointerAt(int x, int y, int buttons) {
  mx = clamp(x, 0, W - 1);
  my = clamp(y, 0, H - 1);
  int b = buttons & 1, click = b && !(held & 1);
  int right = (buttons & 2) && !(held & 2);
  held = buttons;
  if (click || right) {
    keyboard.winTap=keyboard.layoutTap=deleting=0;
  }
#ifdef APERTUM_INSTALLER
  if (ssdStage) { if (click) ssdClick(); return; }
#endif
#ifdef APERTUM_NATIVE
  if (lock) {
    docDrag.pid=docDrag.lastPid=0;
    drag=sizing=-1;
    drawing=filePressed=edgePreview=0;
    scrollCapture=(ScrollTarget){0};
    popup=0;
    if (click) accountClick();
    return;
  }
  if (docMotion(b,right || (click && docDrag.pid))) return;
#endif
  if (desktopPointer(click,right,b) || scrollMotion(b,right)) return;
  if (!lock && click && (menu || dialog || popup) && scrollPress(panelScroll())) return;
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
  if (!b) {
    if (drag>=0 && edgePreview && !dialog && !lock) {
      // Restoring after a drop must return to the pre-drag position.
      win[drag].x=originX;
      win[drag].y=originY;
      placeWindow(win+drag,edgePreview);
    }
    drag=sizing=-1;
    edgePreview=0;
  }
  if (lock || dialog) {
    drag = sizing = -1;
    popup = 0;
    if (lock)
      return;
  }
  if (right && !dialog && !b) {
    popup=menu=0;
    if (my>=dockY) {
      Taskbar bar=taskbarLayout();
      int a=barApp(&bar,mx);
      if (a>=0) dockContext(a);
      else modal(TASKS);
      return;
    }
  }
  if (!dialog && click && my>=dockY) { taskbarClick(); return; }
#ifdef APERTUM_VM
  if (!dialog && click && popup==ACCOUNT_PANEL) { accountsPanel(1); return; }
  if (!dialog && click && popup==SERVICE_PANEL) { servicePanel(1); return; }
#endif
  if (!dialog && click && popup==RUN_PANEL) { runPanel(1); return; }
  if (!dialog && click && popup==QUICK_PANEL) { quickPanel(1); return; }
  if (!dialog && click && (popup==VIEW_PANEL || popup==ALT_PANEL)) { workspaceView(1); return; }
  if (!dialog && click && popup==FILE_ACTIONS) { fileMenu(1); return; }
  if (!dialog && click && popup==DOCK_ACTIONS) { dockMenu(1); return; }
  if (right && !dialog && !b && my < dockY) {
    for (int j=windowCount-1;j>=0;j--) {
      int id=order[j];
      Window t=win[id];
      if (t.shown && (t.full || hit(t.x,t.y,t.w,t.h))) {
        if (appFor(id)==FILES && !menu) fileContext(id);
        return;
      }
    }
    context();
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
    modal(NONE);
    if (my>=dockY) { taskbarClick(); return; }
    if (my < dockY) {
      int a = front();
      if (a < 0)
        return;
      Window t = win[a];
      if (!hit(t.full ? 0 : t.x, t.full ? 0 : t.y, t.full ? W : t.w, 46))
        return;
    }
  }
  if (dialog) {
    if (click)
      dialogClick();
    return;
  }
  if (drag>=0) moveTitle();
  if (!click) return;
  if (menu) {launcherClick(); return;}
  for (int j = windowCount - 1; j >= 0; j--) {
    int a = order[j];
    Window *t = win + a;
    if (!t->shown)
      continue;
    int u = t->full ? 0 : t->x, v = t->full ? 0 : t->y, w = t->full ? W : t->w,
        h = t->full ? workHeight : t->h;
    if (!hit(u, v, w, h))
      continue;
    a=promote(a);
    t=win+a;
    int focused=front()==a;
    openapp(a);
    if (scrollPress(windowScroll(a,a,u,v,w,h))) return;
    // Title bar actions work on the first click even behind another window.
    if (!focused && my >= v + 46 && a != TERM) return;
    if (!t->full && hit(u + w - 22, v + h - 22, 22, 22)) {
      t->snapped=0;
      sizing = a;
      dx = u + w - mx;
      dy = v + h - my;
      return;
    }
    if (my < v + 46) {
      if (titleStrip(a,u,v,w,1)) return;
      if (mx >= u + w - 42)
        requestClose(a);
      else if (mx >= u + w - 84)
        t->full ^= 1;
      else if (mx >= u + w - 126)
        t->shown = 0;
      else dragTitle(a,u,v);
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
#ifdef APERTUM_NATIVE
    if (a>=A1_END && a<APP_END && (nativePorts[a-A1_END].caps&AP_RIGHT_DOCUMENT) &&
        hit(u+4,v+54,APT_COLS*9+9,AP_VISIBLE*24)) {
      docPress(a,u+4,v+54);
      return;
    }
    if (a>=A1_END && a<APP_END && nativePorts[a-A1_END].surface.front &&
        hit(u+4,v+56,APG_W,APG_H)) {
      nativeInput(a,APG_POINT|((U)(my-v-56)<<10)|(U)(mx-u-4));
      return;
    }
    if (a>=A1_END && a<APP_END && !nativePorts[a-A1_END].surface.front && (nativePorts[a-A1_END].kind==NATIVE_FINDER ||
        nativePorts[a-A1_END].kind>=NATIVE_APX) &&
        hit(u+4,v+80,548,AP_VISIBLE*24)) {
      nativeInput(a,AP_CLICK|(U)((my-v-80)/24));
      return;
    }
#endif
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
      fileClick(u,v,keyboard.shift);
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
  desktopShortcuts(1);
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
  if (rows && !held && !lock && !dialog) {
    if (menu) return launcherScroll(rows);
    if (popup==VIEW_PANEL || popup==ALT_PANEL) { moveView(rows); return 1; }
  }
  if (rows && !held && !lock && dialog==TASKS) return taskScroll(rows);
  if (!rows || held || lock || dialog || menu || popup)
    return 0;
  int a = promote(front());
  if (a < 0)
    return 0;
  Window t = win[a];
  int height = t.full ? workHeight : t.h;
  if (!hit(t.full ? 0 : t.x, t.full ? 0 : t.y, t.full ? W : t.w, height))
    return 0;
  rows = clamp(rows, -12, 12);
  ScrollTarget target=windowScroll(a,a,t.full ? 0 : t.x,t.full ? 0 : t.y,
                                   t.full ? W : t.w,height);
  if (target.bar.limit) {
    scrollTo(target,target.bar.first+rows);
    return 1;
  }
  // Retain row navigation in short lists that have no overflow.
  if (target.kind==BAR_PICKER) noteMove(rows);
  else if (target.kind==BAR_FILES && fileCount()<=1) fileNavigate(selection+rows,0);
  else return 0;
  return 1;
}
