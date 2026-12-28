/*
 * koa_gui.h -- the KoaOS desktop: floating windows, PS/2 mouse, keyboard.
 *
 *   gui                  start it            gui boot on|off      start it at every boot (before the login)
 *   gui fb psram|ram     where the framebuffer lives (640x480 always uses PSRAM)
 *
 * Mouse: click icons and buttons, drag title bars, [_] minimizes, [x] closes.
 * Keys:  Alt-Tab next window, Alt-D show desktop, Esc close window (on the empty desktop: start menu), Ctrl-C exit.
 *        Arrows + Enter work in lists and on the desktop icons.
 *
 * One program draws every window from its own state. Terminals and installed apps run as their own processes, each on a
 * window terminal (koa_term.h); ABI 4 apps open widget windows (koa_appwin.h).
 */
#ifndef KOA_GUI_H
#define KOA_GUI_H

#if __has_include("soc/soc_caps.h")
#include "soc/soc_caps.h"
#endif

#if !defined(KOA_NO_GUI) && !defined(KOA_NO_VGA) && SOC_LCD_RGB_SUPPORTED

#include "koa_gfx.h"
#include "koa_ps2mouse.h"

#define GUI_BOOT_FILE  "/config/gui"
#define GUI_SIZE_PATH  "/config/guisize"
#define GUI_MOUSE_PID  (-80)
#define GUI_BUF_BYTES  (640 * 480 / 2)
#define GUI_MAXWIN     8
#define GUI_MAXHIT     200
#define GUI_TITLE_H    14
#define GUI_BAR_H      18            // the taskbar; there is no top bar
#define GUI_NICON      6
#define GUI_MENU_W     148
#define GUI_MENU_H     (20 + 9 * 14 + 4)

bool guiBootFlag() { int fd = sys_open(GUI_BOOT_FILE, K_RD); if (fd < 0) return false; sys_close(fd); return true; }
static void guiBootSet(bool on) {
  if (on) { int fd = sys_open(GUI_BOOT_FILE, K_WR); if (fd >= 0) { sys_write(fd, "1", 1); sys_close(fd); } }
  else sys_unlink(GUI_BOOT_FILE);
}

static bool guiLargeFlag() {
  File f = LittleFS.open(GUI_SIZE_PATH, "r");
  bool on = false;
  if (f) { on = f.read() == '1'; f.close(); }
  return on;
}
static void guiLargeSet(bool on) {
  File f = LittleFS.open(GUI_SIZE_PATH, "w");
  if (f) { f.print(on ? "1\n" : "0\n"); f.close(); }
}

// ================= types =================
enum { WK_FILES, WK_EDIT, WK_SET, WK_GPS, WK_APPS, WK_POWER, WK_TERM, WK_APP, WK_PAGER, WK_TASKS };
struct GPager { uint32_t dst, seen; char in[LK_TEXT]; };
struct GTasks { int sel; int pid[MAXPROC]; int n; char msg[32]; };
struct GApp { int slot; uint32_t gen; char title[24]; };
struct GTerm { Tty* t; int pid; bool done; bool hadWin; char name[32]; };
enum { GK_NONE = -1, GK_UP = 0x100, GK_DOWN, GK_LEFT, GK_RIGHT, GK_HOME, GK_END, GK_PGUP, GK_PGDN, GK_DEL,
       GK_ENTER, GK_BKSP, GK_ESC, GK_ALT_TAB, GK_ALT_D };

struct GWin { bool used, mini; uint8_t kind; int16_t x, y, w, h; void* st; };
struct GHit { int16_t x, y, w, h; uint8_t win, id; int16_t arg; };      // a clickable area, rebuilt on every repaint

struct GEnt { char name[32]; bool dir; uint32_t size; };
struct GFiles { char path[96]; GEnt e[48]; int n, sel, top, mode; char nm[24]; };    // mode: 0 list, 1 new name, 2 confirm delete

#define ED_MAX 3072
struct GEdit { char path[96]; int len, cur, top; bool dirty, ro, warned; char msg[24]; char b[ED_MAX + 1]; uint16_t rs[ED_MAX + 2]; };

struct GNet { char ssid[24]; int8_t rssi; bool open; };
struct GSet { bool naming; char nm[LK_NAME]; int tab, n, sel, state; uint32_t t0; GNet net[10]; char pass[64]; char msg[40]; };  // state: 0 idle 1 scan 2 password 3 connect

// ================= desktop state =================
static GWin     gWin[GUI_MAXWIN];
static uint8_t  gZ[GUI_MAXWIN];                 // window slots, bottom to top
static int      gNz = 0;
static GHit     gHit[GUI_MAXHIT];
static int      gNhit = 0;
static uint8_t* gBuf = nullptr;                 // back buffer: the whole scene without the pointer
static Ps2Mouse gMouse;
static bool     gMouseOwned = false;
static int      gMx = 160, gMy = 120, gBtn = 0, gMxRem = 0, gMyRem = 0;
static int      gDrag = -1, gDx = 0, gDy = 0, gOx = 0, gOy = 0;      // dragged window, grab offset, outline position
static bool     gDirty = true, gPtr = true, gQuit = false;
static int      gIcon = 0;
static bool     gStart = false;                 // start menu open
static int      gSel = 0;                       // highlighted start menu row
static char     gRunName[32];

static void gTxt(int x, int y, const char* s, int fg, int bg, int max) {
  for (int i = 0; s && s[i] && i < max; i++) {
    char c = s[i];
    gfxChar(x + i * 8, y, (c < 32 || c > 126) ? '.' : c, fg, bg, 1);
  }
}
static void gHitAdd(int x, int y, int w, int h, int win, int id, int arg) {
  if (gNhit < GUI_MAXHIT) gHit[gNhit++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)win, (uint8_t)id, (int16_t)arg };
}
// draws a button, returns its width
static int gButton(int x, int y, const char* label, int win, int id, int arg, bool down = false) {
  int w = (int)strlen(label) * 8 + 8;
  gfxRect(x, y, w, 12, down ? C_BLU : C_CYN);
  gfxFrame(x, y, w, 12, C_BLK);
  gfxText(x + 4, y + 2, label, down ? C_WHT : C_BLK, -1);
  gHitAdd(x, y, w, 12, win, id, arg);
  return w;
}

// ================= keyboard =================
static int guiKeyRaw(uint32_t ms) {
  int c = sys_getc_t(ms);
  if (c < 0) return GK_NONE;
  if (c == 3) { gQuit = true; return GK_NONE; }
  if (c == '\r' || c == '\n') return GK_ENTER;
  if (c == 8 || c == 127) return GK_BKSP;
  return c;
}
static int guiKey(uint32_t ms) {
  int c = guiKeyRaw(ms);
  if (c != 27) return c;
  int a = guiKeyRaw(40);
  if (a == GK_NONE) return GK_ESC;
  if (a == '\t') return GK_ALT_TAB;
  if (a == 'd' || a == 'D') return GK_ALT_D;
  if (a != '[' && a != 'O') return GK_NONE;
  int num = 0, d;
  while ((d = guiKeyRaw(40)) != GK_NONE) {
    if (d >= '0' && d <= '9') { num = num * 10 + d - '0'; continue; }
    if (d == ';') { num = 0; continue; }
    switch (d) {
      case 'A': return GK_UP;    case 'B': return GK_DOWN;
      case 'C': return GK_RIGHT; case 'D': return GK_LEFT;
      case 'H': return GK_HOME;  case 'F': return GK_END;
      case '~': return num == 1 ? GK_HOME : num == 3 ? GK_DEL : num == 4 ? GK_END
                     : num == 5 ? GK_PGUP : num == 6 ? GK_PGDN : GK_NONE;
    }
    return GK_NONE;
  }
  return GK_NONE;
}
// shared by every one-line text box
static void gLineKey(char* s, int cap, int k) {
  int n = strlen(s);
  if (k == GK_BKSP && n) s[n - 1] = 0;
  else if (k >= 32 && k < 127 && n < cap - 1) { s[n] = (char)k; s[n + 1] = 0; }
}

// ================= window manager =================
static int gTop() {                                   // the focused window, or -1
  for (int i = gNz - 1; i >= 0; i--) if (!gWin[gZ[i]].mini) return gZ[i];
  return -1;
}
static void gRaise(int w) {
  int j = 0;
  for (int i = 0; i < gNz; i++) if (gZ[i] != w) gZ[j++] = gZ[i];
  gZ[j] = (uint8_t)w;
  gWin[w].mini = false;
  gDirty = true;
}
static void gCycle() {                                // the bottom window comes to the front
  if (gNz) gRaise(gZ[0]);
}
static void gClamp(GWin& w) {
  if (w.w > gfxW) w.w = gfxW;
  if (w.h > gfxH - GUI_BAR_H) w.h = gfxH - GUI_BAR_H;
  if (w.x > gfxW - 24) w.x = gfxW - 24;
  if (w.x < 24 - w.w) w.x = 24 - w.w;
  if (w.y > gfxH - GUI_BAR_H - GUI_TITLE_H) w.y = gfxH - GUI_BAR_H - GUI_TITLE_H;
  if (w.y < 0) w.y = 0;
}
static void gClose(int i) {
  GWin& w = gWin[i];
  if (!w.used) return;
  if (w.kind == WK_EDIT) {
    GEdit* e = (GEdit*)w.st;
    if (e->dirty && !e->warned) { e->warned = true; strlcpy(e->msg, "unsaved! close again", sizeof(e->msg)); gRaise(i); return; }
  }
  if (gDrag == i) gDrag = -1;
  if (w.kind == WK_GPS) resRelease(KC_GPS);
  if (w.kind == WK_TERM) ttyHangup(((GTerm*)w.st)->t);
  if (w.kind == WK_APP) {                       // tell the app its window was closed
    GApp* g = (GApp*)w.st;
    xSemaphoreTake(awMx, portMAX_DELAY);
    if (awWin[g->slot].gen == g->gen) awDismiss(&awWin[g->slot]);
    xSemaphoreGive(awMx);
  }
  if (w.st) guiFree(w.st);
  w.st = nullptr; w.used = false;
  int j = 0;
  for (int k = 0; k < gNz; k++) if (gZ[k] != i) gZ[j++] = gZ[k];
  gNz = j;
  gDirty = true;
}
// finds the open window of this kind (editors: none, there may be several), else makes one
static int gOpen(int kind, int wd, int ht, size_t stSize) {
  if (kind != WK_EDIT && kind != WK_TERM && kind != WK_APP)
    for (int i = 0; i < GUI_MAXWIN; i++) if (gWin[i].used && gWin[i].kind == kind) { gRaise(i); return -1; }
  int i = 0;
  while (i < GUI_MAXWIN && gWin[i].used) i++;
  if (i == GUI_MAXWIN) return -1;
  void* st = nullptr;
  if (stSize) {
    st = guiAlloc(stSize);
    if (!st) return -1;
    memset(st, 0, stSize);
  }
  GWin& w = gWin[i];
  w.used = true; w.mini = false; w.kind = (uint8_t)kind; w.st = st;
  w.w = wd; w.h = ht;
  w.x = 70 + (gNz % 5) * 18; w.y = 8 + (gNz % 5) * 18;
  if (w.x + w.w > gfxW) w.x = gfxW - w.w;
  if (w.x < 0) w.x = 0;
  if (w.y + w.h > gfxH - GUI_BAR_H) w.y = gfxH - GUI_BAR_H - w.h;
  gClamp(w);
  gZ[gNz++] = (uint8_t)i;
  gDirty = true;
  return i;
}
// content area of a window
static void gBody(const GWin& w, int* x, int* y, int* cols, int* h) {
  *x = w.x + 4; *y = w.y + GUI_TITLE_H + 3; *cols = (w.w - 8) / 8; *h = w.h - GUI_TITLE_H - 6;
}

// ================= Files =================
static int entCmp(const void* a, const void* b) {
  const GEnt* x = (const GEnt*)a; const GEnt* y = (const GEnt*)b;
  if (x->dir != y->dir) return x->dir ? -1 : 1;
  return strcmp(x->name, y->name);
}
static void fmLoad(GFiles* f) {
  f->n = 0;
  if (strcmp(f->path, "/")) f->e[f->n++] = { "..", true, 0 };
  int skip = f->n;
  File d = LittleFS.open(f->path);
  if (d && d.isDirectory()) {
    for (File x = d.openNextFile(); x && f->n < 48; x = d.openNextFile()) {
      const char* nm = strrchr(x.name(), '/');
      GEnt& e = f->e[f->n++];
      strlcpy(e.name, nm ? nm + 1 : x.name(), sizeof(e.name));
      e.dir = x.isDirectory();
      e.size = e.dir ? 0 : (uint32_t)x.size();
    }
  }
  qsort(f->e + skip, f->n - skip, sizeof(GEnt), entCmp);
  if (f->sel >= f->n) f->sel = f->n ? f->n - 1 : 0;
}
static bool fmFull(GFiles* f, const char* name, char* out, size_t cap) {
  return snprintf(out, cap, "%s%s%s", f->path, strcmp(f->path, "/") ? "/" : "", name) < (int)cap;
}
static void fmUp(GFiles* f) {
  char* cut = strrchr(f->path, '/');
  if (cut == f->path) strcpy(f->path, "/"); else if (cut) *cut = 0;
  f->sel = f->top = 0; fmLoad(f);
}
static void edOpen(const char* path);
static void fmOpen(GFiles* f) {
  if (f->sel >= f->n) return;
  GEnt& e = f->e[f->sel];
  char p[96];
  if (!strcmp(e.name, "..")) { fmUp(f); return; }
  if (!fmFull(f, e.name, p, sizeof(p))) return;
  if (e.dir) { strlcpy(f->path, p, sizeof(f->path)); f->sel = f->top = 0; fmLoad(f); }
  else edOpen(p);
}
static void fmDraw(int wi, GFiles* f) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  int bx = x;
  bx += gButton(bx, y, "Up", wi, 1, 0) + 4;
  bx += gButton(bx, y, "New", wi, 2, 0) + 4;
  bx += gButton(bx, y, "Del", wi, 3, 0) + 4;
  bx += gButton(bx, y, "<", wi, 4, -1) + 4;
  gButton(bx, y, ">", wi, 4, 1);
  int l = strlen(f->path);
  gTxt(x, y + 15, l > cols ? f->path + l - cols : f->path, C_BLU, C_WHT, cols);
  int rows = (h - 40) / 10;
  if (f->sel < f->top) f->top = f->sel;
  if (f->sel >= f->top + rows) f->top = f->sel - rows + 1;
  for (int i = f->top; i < f->n && i < f->top + rows; i++) {
    int yy = y + 26 + (i - f->top) * 10;
    bool s = i == f->sel;
    if (s) gfxRect(x, yy - 1, cols * 8, 10, C_BLU);
    char t[96], sz[10] = "";
    GEnt& e = f->e[i];
    if (!e.dir) snprintf(sz, sizeof(sz), "%u", (unsigned)e.size);
    snprintf(t, sizeof(t), "%-*.*s %7s", cols - 8, cols - 8, e.name, e.dir ? "<dir>" : sz);
    gTxt(x, yy, t, s ? C_WHT : C_BLK, -1, cols);
    gHitAdd(x, yy - 1, cols * 8, 10, wi, 10, i);
  }
  char m[64] = "";
  if (f->mode == 1) snprintf(m, sizeof(m), "name (end / = folder): %s_", f->nm);
  if (f->mode == 2) snprintf(m, sizeof(m), "delete %s? y/n", f->e[f->sel].name);
  if (m[0]) { int ml = strlen(m); gTxt(x, y + h - 9, ml > cols ? m + ml - cols : m, C_RED, C_WHT, cols); }
}
static void fmClick(GFiles* f, int id, int arg) {
  f->mode = 0;
  if (id == 1 && strcmp(f->path, "/")) fmUp(f);
  else if (id == 2) { f->mode = 1; f->nm[0] = 0; }
  else if (id == 3 && f->n && strcmp(f->e[f->sel].name, "..")) f->mode = 2;
  else if (id == 4 && f->n) f->sel = constrain(f->sel + arg * 8, 0, f->n - 1);
  else if (id == 10) { if (arg == f->sel) fmOpen(f); else f->sel = arg; }     // click again to open
}
static void fmKey(GFiles* f, int k) {
  char p[96];
  if (f->mode == 1) {
    if (k == GK_ESC) { f->mode = 0; return; }
    if (k != GK_ENTER) { gLineKey(f->nm, sizeof(f->nm), k); return; }
    f->mode = 0;
    int l = strlen(f->nm);
    bool dir = l && f->nm[l - 1] == '/';
    if (dir) f->nm[l - 1] = 0;
    if (!f->nm[0] || strchr(f->nm, '/') || !fmFull(f, f->nm, p, sizeof(p))) return;
    if (dir) LittleFS.mkdir(p);
    else if (!LittleFS.exists(p)) { File n = LittleFS.open(p, "w"); if (n) n.close(); }
    fmLoad(f);
  } else if (f->mode == 2) {
    f->mode = 0;
    if ((k == 'y' || k == 'Y') && fmFull(f, f->e[f->sel].name, p, sizeof(p))) {
      if (f->e[f->sel].dir) LittleFS.rmdir(p); else LittleFS.remove(p);
      fmLoad(f);
    }
  } else if (k == GK_UP && f->sel > 0) f->sel--;
  else if (k == GK_DOWN && f->sel < f->n - 1) f->sel++;
  else if (k == GK_ENTER) fmOpen(f);
  else if (k == GK_BKSP && strcmp(f->path, "/")) fmUp(f);
  else if (k == GK_DEL && f->n && strcmp(f->e[f->sel].name, "..")) f->mode = 2;
}

// ================= Editor =================
static void edOpen(const char* path) {
  int wd = gfxW >= 640 ? 480 : 296, ht = gfxH >= 480 ? 320 : 190;
  for (int i = 0; i < GUI_MAXWIN; i++)
    if (gWin[i].used && gWin[i].kind == WK_EDIT && !strcmp(((GEdit*)gWin[i].st)->path, path)) { gRaise(i); return; }
  int wi = gOpen(WK_EDIT, wd, ht, sizeof(GEdit));
  if (wi < 0) return;
  GEdit* e = (GEdit*)gWin[wi].st;
  strlcpy(e->path, path, sizeof(e->path));
  File in = LittleFS.open(path, "r");
  if (!in) return;
  if (in.size() > ED_MAX) { e->ro = true; strlcpy(e->msg, "too big, read-only", sizeof(e->msg)); }
  int n = in.read((uint8_t*)e->b, ED_MAX);
  in.close();
  for (int i = 0; i < n; i++) if (e->b[i] != '\r') e->b[e->len++] = e->b[i];
}
static int edLayout(GEdit* e, int cols) {
  int n = 0, col = 0;
  e->rs[n++] = 0;
  for (int i = 0; i < e->len; i++) {
    if (e->b[i] == '\n') { e->rs[n++] = i + 1; col = 0; }
    else if (++col >= cols) { e->rs[n++] = i + 1; col = 0; }
  }
  return n;
}
static int edLineOf(GEdit* e, int n) {
  int r = n - 1;
  while (r > 0 && e->rs[r] > e->cur) r--;
  return r;
}
static void edSave(GEdit* e) {
  if (e->ro) return;
  File o = LittleFS.open(e->path, "w");
  bool ok = o && o.write((const uint8_t*)e->b, e->len) == (size_t)e->len;
  if (o) o.close();
  if (ok) { e->dirty = false; e->warned = false; }
  strlcpy(e->msg, ok ? "saved" : "save failed", sizeof(e->msg));
}
static void edDraw(int wi, GEdit* e) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  int bx = x + gButton(x, y, "Save", wi, 1, 0) + 6;
  bx += gButton(bx, y, "<", wi, 2, -1) + 4;
  bx += gButton(bx, y, ">", wi, 2, 1) + 6;
  gTxt(bx, y + 2, e->msg[0] ? e->msg : e->dirty ? "*modified" : "", C_RED, C_WHT, (x + cols * 8 - bx) / 8);
  int rows = (h - 16) / 9, n = edLayout(e, cols), cl = edLineOf(e, n);
  if (cl < e->top) e->top = cl;
  if (cl >= e->top + rows) e->top = cl - rows + 1;
  for (int r = 0; r < rows && e->top + r < n; r++) {
    int ln = e->top + r, p = e->rs[ln], end = ln + 1 < n ? e->rs[ln + 1] : e->len;
    for (int c = 0; p < end && c < cols; p++, c++) {
      if (e->b[p] == '\n') break;
      char t[2] = { e->b[p], 0 };
      gTxt(x + c * 8, y + 16 + r * 9, t, C_BLK, -1, 1);
    }
    gHitAdd(x, y + 16 + r * 9, cols * 8, 9, wi, 10, ln);
  }
  int cr = cl - e->top;
  if (cr >= 0 && cr < rows) gfxRect(x + (e->cur - e->rs[cl]) * 8, y + 16 + cr * 9, 2, 8, C_RED);
}
static void edGoto(GEdit* e, int line, int col, int n) {
  line = constrain(line, 0, n - 1);
  int s = e->rs[line], end = line + 1 < n ? e->rs[line + 1] - 1 : e->len;
  e->cur = constrain(s + col, s, end);
}
static void edClick(int wi, GEdit* e, int id, int arg) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  int n = edLayout(e, cols);
  if (id == 1) edSave(e);
  else if (id == 2) edGoto(e, edLineOf(e, n) + arg * ((h - 16) / 9 - 1), 0, n);
  else if (id == 10) edGoto(e, arg, (gMx - x + 4) / 8, n);
}
static void edKey(int wi, GEdit* e, int k) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  int n = edLayout(e, cols), cl = edLineOf(e, n), col = e->cur - e->rs[cl];
  if (k == 19) { edSave(e); return; }                  // Ctrl-S
  e->msg[0] = 0;
  if (k == GK_LEFT && e->cur > 0) e->cur--;
  else if (k == GK_RIGHT && e->cur < e->len) e->cur++;
  else if (k == GK_UP) edGoto(e, cl - 1, col, n);
  else if (k == GK_DOWN) edGoto(e, cl + 1, col, n);
  else if (k == GK_HOME) e->cur = e->rs[cl];
  else if (k == GK_END) edGoto(e, cl, cols, n);
  else if (k == GK_PGUP) edGoto(e, cl - (h - 16) / 9, col, n);
  else if (k == GK_PGDN) edGoto(e, cl + (h - 16) / 9, col, n);
  else if (e->ro) return;
  else if ((k == GK_BKSP && e->cur > 0) || (k == GK_DEL && e->cur < e->len)) {
    if (k == GK_BKSP) e->cur--;
    memmove(e->b + e->cur, e->b + e->cur + 1, e->len - e->cur - 1);
    e->len--; e->dirty = true; e->warned = false;
  } else if (((k >= 32 && k < 127) || k == GK_ENTER) && e->len < ED_MAX) {
    memmove(e->b + e->cur + 1, e->b + e->cur, e->len - e->cur);
    e->b[e->cur++] = k == GK_ENTER ? '\n' : (char)k;
    e->len++; e->dirty = true; e->warned = false;
  }
}

// ================= Settings =================
static void guiSetSize(bool large);
static void gLaunch(int i);

static void stDraw(int wi, GSet* s) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  bool conn = s->tab == 0 || s->tab == 1 || s->tab == 4;
  int bx = x;
  bx += gButton(bx, y, "Connections", wi, 1, 0, conn) + 2;
  bx += gButton(bx, y, "Display", wi, 1, 2, s->tab == 2) + 2;
  gButton(bx, y, "System", wi, 1, 3, s->tab == 3);
  int yy = y + 16;
  if (conn) {
    bx = x + 8;
    bx += gButton(bx, yy, "Wi-Fi", wi, 1, 0, s->tab == 0) + 2;
    bx += gButton(bx, yy, "Bluetooth", wi, 1, 1, s->tab == 1) + 2;
    gButton(bx, yy, "ESP-NOW", wi, 1, 4, s->tab == 4);
    yy += 16;
  }
  int rows = (h - 72) / 10;
  if (rows < 1) rows = 1;
  char t[96];
  if (s->tab == 0) {
    bool up = WiFi.status() == WL_CONNECTED;
    if (up) snprintf(t, sizeof(t), "%s  %s", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    else strlcpy(t, "not connected", sizeof(t));
    gTxt(x, yy, t, C_BLU, C_WHT, cols);
    int b = x + gButton(x, yy + 11, "Scan", wi, 2, 0) + 4;
    gButton(b, yy + 11, "Disconnect", wi, 3, 0);
    yy += 27;
    if (s->state == 2) {
      snprintf(t, sizeof(t), "password for %s:", s->net[s->sel].ssid);
      gTxt(x, yy, t, C_BLK, C_WHT, cols);
      char stars[64];
      int l = strlen(s->pass);
      memset(stars, '*', l); stars[l] = 0;
      gfxFrame(x, yy + 11, cols * 8, 12, C_BLK);
      gTxt(x + 3, yy + 13, l > cols - 2 ? stars + l - (cols - 2) : stars, C_BLK, C_WHT, cols - 2);
      b = x + gButton(x, yy + 28, "Connect", wi, 4, 0) + 4;
      gButton(b, yy + 28, "Cancel", wi, 5, 0);
    } else {
      int first = s->sel >= rows ? s->sel - rows + 1 : 0;
      for (int i = first; i < s->n && i < first + rows; i++, yy += 10) {
        bool sel = i == s->sel;
        if (sel) gfxRect(x, yy - 1, cols * 8, 10, C_BLU);
        snprintf(t, sizeof(t), "%-20.20s %4d %s", s->net[i].ssid, s->net[i].rssi, s->net[i].open ? "open" : "");
        gTxt(x, yy, t, sel ? C_WHT : C_BLK, -1, cols);
        gHitAdd(x, yy - 1, cols * 8, 10, wi, 10, i);
      }
    }
  } else if (s->tab == 1) {
#ifndef KOA_NO_BLE
    snprintf(t, sizeof(t), "%s", !bleInited || !bleEnabled ? "off" : bleLinked ? "keyboard connected" : "on, no keyboard");
    gTxt(x, yy, t, C_BLU, C_WHT, cols);
    int b = x + gButton(x, yy + 11, bleInited && bleEnabled ? "Turn off" : "Turn on", wi, 2, 0) + 4;
    b += gButton(b, yy + 11, "Scan", wi, 3, 0) + 4;
    b += gButton(b, yy + 11, "Forget", wi, 4, 0) + 4;
    gButton(b, yy + 11, "Boot", wi, 5, 0, bleBootFlag());
    yy += 27;
    if (blePasskey >= 0) {
      snprintf(t, sizeof(t), "type %06ld on it, then Enter", (long)blePasskey);
      gTxt(x, yy, t, C_WHT, C_RED, cols);
    } else if (bleReq) gTxt(x, yy, bleReq == 1 ? "scanning..." : "working...", C_RED, C_WHT, cols);
    else if (bleInited) {
      for (int i = 0; i < bleNFound && i < rows; i++, yy += 10) {
        snprintf(t, sizeof(t), "%-24.24s %4d", bleFound[i].name[0] ? bleFound[i].name : "(no name)", bleFound[i].rssi);
        gTxt(x, yy, t, C_BLK, -1, cols);
        gHitAdd(x, yy - 1, cols * 8, 10, wi, 10, i);
      }
      if (bleNFound) gTxt(x, y + h - 9, "click a device to pair", C_BLU, C_WHT, cols);
    }
#else
    gTxt(x, yy, "no Bluetooth in this build", C_BLK, C_WHT, cols);
#endif
  } else if (s->tab == 2) {
    gTxt(x, yy, "desktop size", C_BLK, C_WHT, cols);
    int b = x + gButton(x, yy + 11, "320x240", wi, 2, 0, gfxW < 640) + 4;
    gButton(b, yy + 11, "640x480", wi, 2, 1, gfxW >= 640);
    gTxt(x, yy + 26, "640x480 is VGA only", C_BLU, C_WHT, cols);
    gButton(x, yy + 42, guiBootFlag() ? "Start at boot: ON" : "Start at boot: OFF", wi, 3, 0);
    gTxt(x, yy + 60, gMouse.present ? "mouse: found" : "mouse: not found", C_BLK, C_WHT, cols);
    gButton(x, yy + 72, "Detect mouse", wi, 4, 0);
  } else if (s->tab == 4) {
    netLoad();
    snprintf(t, sizeof(t), "link %s, %d nearby", netOn() ? "on" : "off", netOn() ? netLink.ndev : 0);
    gTxt(x, yy, t, C_BLU, C_WHT, cols);
    int b = x + gButton(x, yy + 11, netOn() ? "Turn off" : "Turn on", wi, 2, 0) + 4;
    b += gButton(b, yy + 11, "Boot", wi, 3, 0, netCfg.boot) + 4;
    gButton(b, yy + 11, "Pager", wi, 7, 0);
    snprintf(t, sizeof(t), "channel %d", netCfg.ch);
    gTxt(x, yy + 28, t, C_BLK, C_WHT, cols);
    b = x + 96 + gButton(x + 96, yy + 26, " - ", wi, 4, -1) + 4;
    gButton(b, yy + 26, " + ", wi, 4, 1);
    b = x + gButton(x, yy + 42, "ESP-NOW", wi, 5, 1, netCfg.espnow) + 4;
    gButton(b, yy + 42, "Wi-Fi only", wi, 5, 0, !netCfg.espnow);
    gButton(x, yy + 58, netCfg.autoAccept ? "Accept files: ALWAYS" : "Accept files: ASK", wi, 6, 0);
    if (s->naming) { snprintf(t, sizeof(t), "name: %s_", s->nm); gTxt(x, yy + 76, t, C_BLK, C_WHT, cols); gTxt(x, yy + 87, "Enter saves, Esc cancels", C_BLU, C_WHT, cols); }
    else { snprintf(t, sizeof(t), "name: %s", netCfg.name); gTxt(x, yy + 76, t, C_BLK, C_WHT, cols); gButton(x, yy + 87, "Rename", wi, 8, 0); }
  } else {
    const char* const lab[5] = { "up", "heap free", "psram free", "video", "chip" };
    char v[5][32];
    unsigned long sec = sys_uptime() / 1000, pf, pt;
    guiPsram(&pf, &pt);
    snprintf(v[0], 32, "%lu:%02lu:%02lu", sec / 3600, (sec / 60) % 60, sec % 60);
    snprintf(v[1], 32, "%u KB", (unsigned)(ESP.getFreeHeap() / 1024));
    snprintf(v[2], 32, "%lu KB", pf / 1024);
    strlcpy(v[3], rcaActive() ? "RCA" : "VGA", 32);
    snprintf(v[4], 32, "ESP32-S3 %u MHz", (unsigned)getCpuFrequencyMhz());
    for (int i = 0; i < 5; i++) {
      snprintf(t, sizeof(t), "%-11s %s", lab[i], v[i]);
      gTxt(x, yy + i * 12, t, C_BLK, C_WHT, cols);
    }
    gButton(x, yy + 64, "Task manager", wi, 2, 0);
  }
  if (s->msg[0] && s->tab == 0) gTxt(x, y + h - 9, s->msg, C_RED, C_WHT, cols);
}
static void wifiConnect(GSet* s) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  netHold(20000);
  WiFi.disconnect();
  WiFi.begin(s->net[s->sel].ssid, s->net[s->sel].open ? nullptr : s->pass);
  memset(s->pass, 0, sizeof(s->pass));
  s->state = 3; s->t0 = millis();
  strlcpy(s->msg, "connecting...", sizeof(s->msg));
}
static void stClick(int wi, GSet* s, int id, int arg) {
  (void)wi;
  if (id == 1) { s->tab = arg; s->naming = false; return; }
  if (s->tab == 3) { if (id == 2) gLaunch(8); return; }
  if (s->tab == 4) {
    netLoad();
    if (id == 2) { if (netOn()) netStop(); else netStart(); }
    else if (id == 3) { netCfg.boot = !netCfg.boot; netSave(); }
    else if (id == 4) { netCfg.ch = constrain(netCfg.ch + arg, 1, 10); netSave(); }
    else if (id == 5) { netCfg.espnow = arg; netSave(); }
    else if (id == 6) { netCfg.autoAccept = !netCfg.autoAccept; netSave(); if (netOn()) { netLock(); netLink.autoAccept = netCfg.autoAccept; netUnlock(); } }
    else if (id == 7) gLaunch(7);
    else if (id == 8) { s->naming = true; strlcpy(s->nm, netCfg.name, sizeof(s->nm)); }
    return;
  }
  if (s->tab == 0) {
    if (id == 2 && s->state != 3) {
      WiFi.mode(WIFI_STA);
      netHold(16000);
      WiFi.scanDelete();
      WiFi.scanNetworks(true);                        // in the background, so the desktop keeps running
      s->state = 1; s->n = s->sel = 0; s->t0 = millis();
      strlcpy(s->msg, "scanning...", sizeof(s->msg));
    } else if (id == 3) { WiFi.disconnect(); s->state = 0; s->msg[0] = 0; }
    else if (id == 4 && s->state == 2) wifiConnect(s);
    else if (id == 5) { s->state = 0; memset(s->pass, 0, sizeof(s->pass)); }
    else if (id == 10 && (s->state == 0)) {
      s->sel = arg; s->pass[0] = 0;
      if (s->net[arg].open) wifiConnect(s); else s->state = 2;
    }
  } else if (s->tab == 1) {
#ifndef KOA_NO_BLE
    if (id == 2) bleEnable(!(bleInited && bleEnabled));
    else if (id == 5) bleBootSet(!bleBootFlag());
    else if (bleInited && bleEnabled && !bleReq) {
      if (id == 3) { bleScanAll = false; bleReq = 1; }
      else if (id == 4 && bleHaveAddr) bleReq = 3;
      else if (id == 10 && arg < bleNFound) { blePairIdx = arg; bleReq = 2; }
    }
#endif
  } else if (s->tab == 2) {
    if (id == 2) guiSetSize(arg != 0);
    else if (id == 3) guiBootSet(!guiBootFlag());
    else if (id == 4 && gMouseOwned) gMouse.begin();
  }
}
static void stKey(GSet* s, int k) {
  if (s->tab == 4 && s->naming) {
    if (k == GK_ENTER) { if (s->nm[0]) netSetName(s->nm); s->naming = false; }
    else if (k == GK_ESC) s->naming = false;
    else gLineKey(s->nm, sizeof(s->nm), k);
  }
  if (s->tab != 0) return;
  if (s->state == 2) {
    if (k == GK_ENTER) wifiConnect(s);
    else if (k == GK_ESC) s->state = 0;
    else gLineKey(s->pass, sizeof(s->pass), k);
  } else if (k == GK_UP && s->sel > 0) s->sel--;
  else if (k == GK_DOWN && s->sel < s->n - 1) s->sel++;
  else if (k == GK_ENTER && s->n && s->state == 0) stClick(0, s, 10, s->sel);
}
static void stTick(GSet* s) {                         // background scan / connect progress
  if (s->state == 1) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING && millis() - s->t0 < 15000) return;
    for (int i = 0; i < n && s->n < 10; i++) {
      String id = WiFi.SSID(i);
      if (!id.length()) continue;
      GNet& e = s->net[s->n++];
      strlcpy(e.ssid, id.c_str(), sizeof(e.ssid));
      e.rssi = (int8_t)WiFi.RSSI(i);
      e.open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    }
    WiFi.scanDelete();
    s->state = 0;
    strlcpy(s->msg, s->n ? "click a network" : "no networks found", sizeof(s->msg));
    gDirty = true;
  } else if (s->state == 3) {
    bool ok = WiFi.status() == WL_CONNECTED;
    if (!ok && millis() - s->t0 < 15000) return;
    s->state = 0;
    strlcpy(s->msg, ok ? "connected" : "failed (wrong password?)", sizeof(s->msg));
    gDirty = true;
  }
}

// ================= GPS, Apps, Power =================
static void gpsDraw(int wi) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  GpsInfo g;
  sys_gpsinfo(&g);
  char t[6][40] = {};
  strlcpy(t[0], !g.on ? "GPS off" : g.locValid ? "FIX" : "searching...", 40);
  if (g.locValid) {
    snprintf(t[1], 40, "lat  %.6f", g.lat);
    snprintf(t[2], 40, "lon  %.6f", g.lng);
    snprintf(t[3], 40, "alt  %.1f m", g.alt);
    snprintf(t[4], 40, "spd  %.1f mph", g.mph);
  }
  snprintf(t[5], 40, "sats %d", g.sats);
  for (int i = 0; i < 6; i++) gTxt(x, y + 2 + i * 11, t[i], C_BLK, C_WHT, cols);
}

struct GApps { int n, sel; char name[20][26]; };
static void apLoad(GApps* a) {
  char nm[48]; int sz;
  a->n = 0;
  for (int i = 0; a->n < 20 && sys_readdir("/apps", i, nm, sizeof(nm), &sz) == 1; i++) {
    const char* leaf = strrchr(nm, '/');
    leaf = leaf ? leaf + 1 : nm;
    if (*leaf && *leaf != '.') strlcpy(a->name[a->n++], leaf, sizeof(a->name[0]));
  }
}
static void apDraw(int wi, GApps* a) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  if (!a->n) { gTxt(x, y, "no apps installed yet", C_BLK, C_WHT, cols); return; }
  int rows = h / 11, first = a->sel >= rows ? a->sel - rows + 1 : 0;
  for (int i = first; i < a->n && i < first + rows; i++) {
    int yy = y + (i - first) * 11;
    bool s = i == a->sel;
    if (s) gfxRect(x, yy, cols * 8, 11, C_BLU);
    gTxt(x + 2, yy + 2, a->name[i], s ? C_WHT : C_BLK, -1, cols);
    gHitAdd(x, yy, cols * 8, 11, wi, 10, i);
  }
}
static void apRun(GApps* a) {
  if (a->n) strlcpy(gRunName, a->name[a->sel], sizeof(gRunName));
}

static void pwDraw(int wi) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  gButton(x + 4, y + 4, "Exit to shell", wi, 1, 0);
  gButton(x + 4, y + 22, "Reboot", wi, 2, 0);
}

// ================= painting =================
static const char* const gIconName[7] = { "Files", "Editor", "Settings", "GPS", "Apps", "Term", "Power" };

// a shell or program in its own window
static void gOpenTerm(const char* prog, const char* name) {
  int cols = gfxW >= 640 ? 72 : 37, rows = gfxW >= 640 ? 28 : 17;
  Tty* t = ttyWindow(cols, rows);
  if (!t) return;                                       // all terminals in use
  int wi = gOpen(WK_TERM, cols * 8 + 8, rows * 9 + GUI_TITLE_H + 6, sizeof(GTerm));
  if (wi < 0) { ttyHangup(t); return; }
  GTerm* g = (GTerm*)gWin[wi].st;
  g->t = t;
  strlcpy(g->name, name, sizeof(g->name));
  gSpawnTty = t;
  g->pid = sys_spawn(prog, "", -1, false);
  gSpawnTty = NULL;
  if (g->pid < 0) {
    char msg[64];
    snprintf(msg, sizeof(msg), "cannot run %s (error %d)\n", prog, g->pid);
    ttyWrite(t, msg, strlen(msg));
    g->done = true;
  }
}
static void gTermDraw(const GWin& w, GTerm* g, bool focus) {
  KTerm* k = g->t->term;
  int bx = w.x + 4, by = w.y + GUI_TITLE_H + 3;
  int cols = (w.w - 8) / 8, rows = (w.h - GUI_TITLE_H - 6) / 9;
  if (cols > k->cols) cols = k->cols;
  if (rows > k->rows) rows = k->rows;
  int skip = k->cy >= rows ? k->cy - rows + 1 : 0;       // a shrunken window follows the cursor
  gfxRect(w.x + 2, w.y + GUI_TITLE_H + 1, w.w - 4, w.h - GUI_TITLE_H - 3, C_BLK);
  for (int y = 0; y < rows; y++) {
    int l = ktLine(k, y + skip - k->view);
    for (int x = 0; x < cols; x++) {
      char ch = k->ch[l][x];
      int fg = k->at[l][x] & 7, bg = (k->at[l][x] >> 4) & 7;
      if (bg) gfxRect(bx + x * 8, by + y * 9, 8, 9, bg);
      if (ch != ' ') gfxChar(bx + x * 8, by + y * 9, ch, fg, -1, 1);
    }
  }
  if (focus && !g->done && !k->view && k->cx < cols) gfxRect(bx + k->cx * 8, by + (k->cy - skip) * 9 + 7, 8, 2, C_WHT);
}
// reaps finished programs; true if any terminal window changed on screen
static bool gTermTick() {
  bool changed = false;
  for (int i = 0; i < GUI_MAXWIN; i++) {
    if (!gWin[i].used || gWin[i].kind != WK_TERM) continue;
    GTerm* g = (GTerm*)gWin[i].st;
    if (!g->done) {
      Proc* p = procByPid(g->pid);
      if (!p || p->state == P_ZOMBIE) {
        if (p) p->used = false;
        g->done = true;
        if (!strcmp(g->name, "Terminal") || g->hadWin) { gClose(i); changed = true; continue; }
        ttyWrite(g->t, "\n[finished: Esc closes]\n", 24);
      }
    }
    if (g->t->term->changed && !gWin[i].mini) { g->t->term->changed = false; changed = true; }
  }
  return changed;
}
// keys for a focused terminal window go to it as raw bytes; only the desktop shortcuts are kept back
static void gTermKeys(int win) {
  GTerm* g = (GTerm*)gWin[win].st;
  int c = sys_getc_t(8);
  for (int n = 0; c >= 0 && n < 64; n++) {
    char seq[4] = { (char)c };
    int len = 1;
    if (c == 27) {
      int a = sys_getc_t(30);
      if (a == '\t') { gCycle(); return; }
      if (a == 'd' || a == 'D') { for (int i = 0; i < GUI_MAXWIN; i++) gWin[i].mini = true; gDirty = true; return; }
      if (a >= 0) seq[len++] = (char)a;
      if (a == '[') {
        int d = sys_getc_t(30);
        if (d >= 0) seq[len++] = (char)d;
        if (d == '5' || d == '6') {                       // PgUp / PgDn: scrollback
          int e = sys_getc_t(30);
          if (e == '~') { ktScroll(g->t->term, d == '5' ? 10 : -10); return; }
          if (e >= 0) seq[len++] = (char)e;
        }
      }
      if (len == 1 && g->done) { gClose(win); return; }
    }
    if (!g->done) {
      g->t->term->view = 0;
      for (int i = 0; i < len; i++) ttyInput(g->t, seq[i]);
    }
    c = sys_getc_t(0);
  }
}

// ---- windows that apps own (ABI 4) ----
static void gAppDraw(int wi, GApp* g, bool focus) {
  GWin& w = gWin[wi];
  int ox = w.x + 2, oy = w.y + GUI_TITLE_H + 1;
  xSemaphoreTake(awMx, portMAX_DELAY);
  AwWin* a = &awWin[g->slot];
  if (!a->used || a->gen != g->gen) { xSemaphoreGive(awMx); return; }
  gfxRect(ox, oy, w.w - 4, w.h - GUI_TITLE_H - 3, C_WHT);
  bool typing = focus;                                   // the cursor shows in the first input only
  for (int id = 0; id < a->nw; id++) {
    AwWidget* d = &a->wd[id];
    int x = ox + d->x, y = oy + d->y;
    if (x + d->w > w.x + w.w - 2 || y + d->h > w.y + w.h - 2) continue;    // window shrunk by a small screen
    int cols = awCols(d), rows = (d->h - 4) / 10;
    if (d->type == KW_LABEL) gTxt(x, y + 1, d->text, C_BLK, C_WHT, d->w / 8);
    else if (d->type == KW_BUTTON) gButton(x, y, d->text, wi, id + 1, 0);
    else if (d->type == KW_INPUT) {
      gfxFrame(x, y, d->w, d->h, C_BLK);
      int len = strlen(d->text), skip = len >= cols ? len - cols + 1 : 0;
      gTxt(x + 3, y + 3, d->text + skip, C_BLK, C_WHT, cols);
      if (typing) { gfxRect(x + 3 + (len - skip) * 8, y + 3, 2, 8, C_BLU); typing = false; }
    } else {
      gfxFrame(x, y, d->w, d->h, C_BLK);
      int top;
      if (d->type == KW_LOG) { top = d->n - rows - d->back; if (top < 0) top = 0; }
      else top = (d->sel >= rows) ? d->sel - rows + 1 : 0;
      for (int r = 0; r < rows && top + r < d->n; r++) {
        bool sel = d->type == KW_LIST && top + r == d->sel;
        int ry = y + 2 + r * 10;
        if (sel) gfxRect(x + 1, ry, d->w - 2, 10, C_BLU);
        gTxt(x + 3, ry + 1, awRow(d, top + r), sel ? C_WHT : C_BLK, sel ? C_BLU : C_WHT, cols);
        if (d->type == KW_LIST) gHitAdd(x + 1, ry, d->w - 2, 10, wi, id + 1, top + r);
      }
    }
  }
  xSemaphoreGive(awMx);
}
static void gAppClick(GApp* g, int id, int arg) {
  xSemaphoreTake(awMx, portMAX_DELAY);
  AwWin* a = &awWin[g->slot];
  if (a->used && a->gen == g->gen && id >= 1 && id <= a->nw) {
    AwWidget* d = &a->wd[id - 1];
    if (d->type == KW_BUTTON) awPost(a, KEV_CLICK, id - 1, 0);
    else if (d->type == KW_LIST) { d->sel = arg; awPost(a, KEV_SELECT, id - 1, arg); }
  }
  xSemaphoreGive(awMx);
}
static void gAppKey(GApp* g, int k) {
  xSemaphoreTake(awMx, portMAX_DELAY);
  AwWin* a = &awWin[g->slot];
  if (a->used && a->gen == g->gen) {
    AwWidget* in = NULL; AwWidget* log = NULL; int inId = 0;
    for (int id = 0; id < a->nw; id++) {
      if (!in && a->wd[id].type == KW_INPUT) { in = &a->wd[id]; inId = id; }
      if (!log && a->wd[id].type == KW_LOG) log = &a->wd[id];
    }
    int len = in ? strlen(in->text) : 0;
    if (log && (k == GK_PGUP || k == GK_PGDN)) {
      log->back += k == GK_PGUP ? 5 : -5;
      if (log->back > log->n - 1) log->back = log->n - 1;
      if (log->back < 0) log->back = 0;
    } else if (in && k == GK_ENTER) {
      awCopy(in->sent, in->text, AW_TEXT); in->text[0] = 0;
      if (log) log->back = 0;
      awPost(a, KEV_ENTER, inId, 0);
    } else if (in && k == GK_BKSP) { if (len) in->text[len - 1] = 0; }
    else if (in && k >= 32 && k < 127 && len < AW_TEXT - 1) { in->text[len] = k; in->text[len + 1] = 0; }
  }
  xSemaphoreGive(awMx);
}
// opens and closes desktop windows to match what apps have asked for; true if something needs repainting
static bool gAppSync() {
  bool changed = false;
  bool shown[AW_WINS] = {};
  for (int i = 0; i < GUI_MAXWIN; i++) {
    if (!gWin[i].used || gWin[i].kind != WK_APP) continue;
    GApp* g = (GApp*)gWin[i].st;
    AwWin* a = &awWin[g->slot];
    if (!a->used || a->gen != g->gen) { gClose(i); changed = true; continue; }
    shown[g->slot] = true;
    if (a->changed && !gWin[i].mini) { a->changed = false; changed = true; }
  }
  for (int s = 0; s < AW_WINS; s++) {
    AwWin* a = &awWin[s];
    if (!a->used || a->dismissed || shown[s]) continue;
    int wi = gOpen(WK_APP, a->w + 4, a->h + GUI_TITLE_H + 4, sizeof(GApp));
    if (wi < 0) continue;
    GApp* g = (GApp*)gWin[wi].st;
    g->slot = s; g->gen = a->gen;
    awCopy(g->title, a->title, sizeof(g->title));
    for (int i = 0; i < GUI_MAXWIN; i++) {               // tuck away the terminal that launched it
      if (!gWin[i].used || gWin[i].kind != WK_TERM) continue;
      GTerm* t = (GTerm*)gWin[i].st;
      if (t->pid == a->pid) { gWin[i].mini = true; t->hadWin = true; }
    }
    changed = true;
  }
  return changed;
}

// ================= Pager: messages and files over the link =================
static void pgDraw(int wi, GPager* g) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  int w = cols * 8;
  if (!netOn()) {
    gTxt(x, y, "the link is off", C_BLK, C_WHT, cols);
    gButton(x, y + 14, "Turn on", wi, 1, 0);
    return;
  }
  netLock();
  KoaLink& l = netLink;
  const int side = 104, rx = x + side + 6, rcols = (w - side - 6) / 8;
  gfxFrame(x, y, side, h - 16, C_BLK);
  for (int i = -1, row = 0; i < l.ndev && row * 10 + 14 < h - 16; i++, row++) {
    uint32_t id = i < 0 ? LK_ALL : l.dev[i].id;
    bool sel = id == g->dst;
    if (sel) gfxRect(x + 1, y + 2 + row * 10, side - 2, 10, C_BLU);
    gTxt(x + 3, y + 3 + row * 10, i < 0 ? "everyone" : l.dev[i].name, sel ? C_WHT : C_BLK, -1, (side - 6) / 8);
    gHitAdd(x + 1, y + 2 + row * 10, side - 2, 10, wi, 2, i);
  }
  int bottom = y + h - 16;                        // above the input line
  if (l.rx.state == 1) {
    char t[80];
    snprintf(t, sizeof(t), "%s: %s (%lu bytes)?", l.who(l.rx.src), l.rx.name, (unsigned long)l.rx.size);
    bottom -= 26;
    gTxt(rx, bottom + 2, t, C_WHT, C_RED, rcols);
    int b = rx + gButton(rx, bottom + 13, "Accept", wi, 3, 0) + 4;
    gButton(b, bottom + 13, "Reject", wi, 4, 0);
  } else if (l.tx.state || l.rx.state == 2) {
    char t[80];
    if (l.rx.state == 2) snprintf(t, sizeof(t), "receiving %s %u%%", l.rx.name, (unsigned)(l.rx.n ? l.rx.next * 100 / l.rx.n : 0));
    else snprintf(t, sizeof(t), "%s %s %u%%", l.tx.state == 1 ? "offering" : "sending", l.tx.name, (unsigned)(l.tx.n ? l.tx.base * 100 / l.tx.n : 0));
    bottom -= 14;
    gTxt(rx, bottom + 2, t, C_BLU, C_WHT, rcols - 8);
    gButton(x + w - 58, bottom, "Cancel", wi, 5, 0);
  }
  if (l.ls.n) {                                   // a shared-file list: click to fetch
    int room = (bottom - y) / 20;
    for (int i = 0; i < l.ls.n && i < room; i++) {
      bottom -= 10;
      gTxt(rx, bottom + 1, l.ls.e[i].name, C_BLU, C_WHT, rcols);
      gHitAdd(rx, bottom, rcols * 8, 10, wi, 6, i);
    }
    bottom -= 10;
    gTxt(rx, bottom + 1, "shared files (click to get):", C_BLK, C_WHT, rcols);
  }
  int rows = (bottom - y) / 10, used = 0;
  for (int i = l.nlog - 1; i >= 0 && used < rows; i--) {       // newest at the bottom, long ones wrapped
    LkMsg& m = l.log[i];
    char t[LK_TEXT + 40];
    int len = snprintf(t, sizeof(t), "%s%s: %s%s", m.mine ? "> " : "", m.name, m.text,
                       m.mine ? (m.state == 0 ? " ..." : m.state == 2 ? " (not delivered)" : "") : "");
    int lines = (len + rcols - 1) / rcols;
    for (int k = lines - 1; k >= 0 && used < rows; k--, used++)
      gTxt(rx, bottom - (used + 1) * 10, t + k * rcols, m.mine ? C_BLU : C_BLK, C_WHT, rcols);
  }
  netUnlock();
  int iy = y + h - 14, ic = cols - 1, len = strlen(g->in);
  gfxFrame(x, iy, w, 13, C_BLK);
  gTxt(x + 3, iy + 3, len >= ic ? g->in + len - ic + 1 : g->in, C_BLK, C_WHT, ic);
  if (!len) gTxt(x + 3, iy + 3, "message, /ls, /get x, /send /path", C_BLU, C_WHT, ic);
}
static void pgClick(GPager* g, int id, int arg) {
  if (id == 1) { netStart(); return; }
  if (!netOn()) return;
  netLock();
  if (id == 2) g->dst = arg < 0 ? LK_ALL : arg < netLink.ndev ? netLink.dev[arg].id : g->dst;
  else if (id == 3) netLink.accept();
  else if (id == 4) netLink.reject();
  else if (id == 5) netLink.cancel();
  else if (id == 6 && arg < netLink.ls.n) { netLink.get(g->dst, netLink.ls.e[arg].name); netLink.ls.n = 0; }
  netUnlock();
}
static void pgKey(GPager* g, int k) {
  if (k != GK_ENTER) { gLineKey(g->in, sizeof(g->in), k); return; }
  if (!netOn() || !g->in[0]) return;
  netLock();
  bool one = g->dst != LK_ALL;
  if (!strcmp(g->in, "/ls") && one) netLink.list(g->dst);
  else if (!strncmp(g->in, "/get ", 5) && one) netLink.get(g->dst, g->in + 5);
  else if (!strncmp(g->in, "/send ", 6) && one) { if (!netLink.sendFile(g->dst, g->in + 6)) netIO.event("cannot send that file"); }
  else if (g->in[0] == '/') netIO.event("pick a device first, then /ls, /get name or /send /path");
  else netLink.sendMsg(g->dst, g->in);
  netUnlock();
  g->in[0] = 0;
}

// ================= Task manager =================
static void tkDraw(int wi, GTasks* g) {
  int x, y, cols, h;
  gBody(gWin[wi], &x, &y, &cols, &h);
  char t[80];
  gTxt(x, y, "PID NAME           STATE  USING", C_BLU, C_WHT, cols);
  g->n = 0;
  int rows = (h - 40) / 10;
  for (int i = 0; i < MAXPROC; i++) if (procs[i].used) g->pid[g->n++] = procs[i].pid;
  if (g->sel >= g->n) g->sel = g->n ? g->n - 1 : 0;
  int first = g->sel >= rows ? g->sel - rows + 1 : 0;
  for (int i = first; i < g->n && i < first + rows; i++) {
    Proc* p = procByPid(g->pid[i]);
    if (!p) continue;
    int yy = y + 11 + (i - first) * 10;
    snprintf(t, sizeof(t), "%3d %-14.14s %-6s %s%s%s", p->pid, p->name, p->state == P_ZOMBIE ? "done" : p->killed ? "ending" : "run",
             p->held & KC_WIFI ? "wifi " : "", p->held & KC_GPS ? "gps " : "", p->held & KC_LORA ? "lora" : "");
    bool sel = i == g->sel;
    if (sel) gfxRect(x, yy - 1, cols * 8, 10, C_BLU);
    gTxt(x, yy, t, sel ? C_WHT : C_BLK, -1, cols);
    gHitAdd(x, yy - 1, cols * 8, 10, wi, 1, i);
  }
  gButton(x, y + h - 24, "End task", wi, 2, 0);
  gTxt(x + 80, y + h - 22, g->msg, C_RED, C_WHT, cols - 10);
  snprintf(t, sizeof(t), "free: %u KB internal, %u KB psram", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getFreePsram() / 1024));
  gTxt(x, y + h - 9, t, C_BLK, C_WHT, cols);
}
static void tkEnd(GTasks* g) {
  if (g->sel >= g->n) return;
  Proc* p = procByPid(g->pid[g->sel]);
  if (!p) return;
  if ((p->flags & PF_NOKILL) || p->pid == 1 || p->pid == guiPid) strlcpy(g->msg, "that one is protected", sizeof(g->msg));
  else { p->killed = true; g->msg[0] = 0; }
}
static void tkKey(GTasks* g, int k) {
  if (k == GK_UP && g->sel > 0) g->sel--;
  else if (k == GK_DOWN && g->sel < g->n - 1) g->sel++;
  else if (k == GK_DEL) tkEnd(g);
}

static void gLaunch(int i) {
  bool big = gfxW >= 640;
  int wi;
  switch (i) {
    case 7: {
      int wi = gOpen(WK_PAGER, gfxW >= 640 ? 480 : 312, gfxW >= 640 ? 300 : 200, sizeof(GPager));
      if (wi >= 0) ((GPager*)gWin[wi].st)->dst = LK_ALL;
      break;
    }
    case 8: gOpen(WK_TASKS, gfxW >= 640 ? 320 : 280, gfxW >= 640 ? 220 : 190, sizeof(GTasks)); break;
    case 0:
      wi = gOpen(WK_FILES, big ? 320 : 272, big ? 300 : 180, sizeof(GFiles));
      if (wi >= 0) { GFiles* f = (GFiles*)gWin[wi].st; strcpy(f->path, "/"); fmLoad(f); }
      break;
    case 1: edOpen("/home/notes.txt"); break;
    case 2: gOpen(WK_SET, big ? 344 : 300, big ? 260 : 190, sizeof(GSet)); break;
    case 3:
      if (resAcquire(KC_GPS) != 0) break;
      if (gOpen(WK_GPS, 200, 92, 0) < 0) {
        bool have = false;
        for (int k = 0; k < GUI_MAXWIN; k++) if (gWin[k].used && gWin[k].kind == WK_GPS) have = true;
        if (!have) resRelease(KC_GPS);
      }
      break;
    case 4:
      wi = gOpen(WK_APPS, 248, big ? 260 : 170, sizeof(GApps));
      if (wi >= 0) apLoad((GApps*)gWin[wi].st);
      break;
    case 5: gOpenTerm("sh", "Terminal"); break;
    case 6: gOpen(WK_POWER, 140, 58, 0); break;
  }
  gDirty = true;
}

static const char* gTitle(const GWin& w) {
  if (w.kind == WK_TERM) return ((GTerm*)w.st)->name;
  if (w.kind == WK_APP) return ((GApp*)w.st)->title;
  if (w.kind == WK_PAGER) return "Pager";
  if (w.kind == WK_TASKS) return "Tasks";
  if (w.kind == WK_EDIT) {
    const char* p = ((GEdit*)w.st)->path;
    const char* s = strrchr(p, '/');
    return s ? s + 1 : p;
  }
  static const char* const t[6] = { "Files", "Editor", "Settings", "GPS", "Apps", "Power" };
  return t[w.kind];
}

// two colours in a checkerboard: the in-between shades this 8 colour palette does not have (whole bytes, so it is fast)
static void gShade(int x, int y, int w, int h, int a, int b) {
  uint8_t* f = gfxDst();
  if (!f) return;
  int x1 = (x + w) & ~1, y1 = y + h;
  x = x < 0 ? 0 : (x + 1) & ~1;
  if (y < 0) y = 0;
  if (x1 > gfxW) x1 = gfxW;
  if (y1 > gfxH) y1 = gfxH;
  if (x >= x1) return;
  for (int yy = y; yy < y1; yy++)
    memset(f + yy * (gfxW / 2) + x / 2, (yy & 1) ? (b | (a << 4)) : (a | (b << 4)), (x1 - x) / 2);
}
static void gShadowTxt(int x, int y, const char* t, int fg) {
  gfxText(x + 1, y + 1, t, C_BLK, -1);
  gfxText(x, y, t, fg, -1);
}

static void gIconPic(int i, int x, int y) {             // 24 x 22
  switch (i) {
    case 0:                                              // folder
      gfxRect(x + 1, y + 2, 10, 4, C_YEL);
      gfxRect(x + 1, y + 5, 22, 15, C_YEL); gfxFrame(x + 1, y + 5, 22, 15, C_BLK); break;
    case 1:                                              // notepad
      gfxRect(x + 4, y, 16, 21, C_WHT); gfxFrame(x + 4, y, 16, 21, C_BLK);
      for (int k = 0; k < 5; k++) gfxRect(x + 7, y + 4 + k * 3, 10, 1, C_BLU); break;
    case 2:                                              // gear
      gfxRect(x + 10, y, 4, 22, C_WHT); gfxRect(x + 1, y + 9, 22, 4, C_WHT);
      gfxCircle(x + 12, y + 11, 7, C_WHT, true); gfxCircle(x + 12, y + 11, 3, C_BLK, true); break;
    case 3:                                              // target
      gfxCircle(x + 12, y + 11, 10, C_WHT, true); gfxCircle(x + 12, y + 11, 6, C_RED, true); gfxCircle(x + 12, y + 11, 2, C_WHT, true); break;
    case 4:                                              // app tiles
      gfxRect(x + 2, y + 1, 9, 9, C_RED); gfxRect(x + 13, y + 1, 9, 9, C_GRN);
      gfxRect(x + 2, y + 12, 9, 9, C_YEL); gfxRect(x + 13, y + 12, 9, 9, C_MAG); break;
    case 5:                                              // terminal
      gfxRect(x, y + 1, 24, 19, C_BLK); gfxFrame(x, y + 1, 24, 19, C_WHT); gfxText(x + 3, y + 6, ">_", C_WHT, -1); break;
  }
}

static void gTitleBtn(int x, int y, const char* c, int fill, int win, int id) {
  gfxRect(x, y, 11, 11, fill);
  gfxFrame(x, y, 11, 11, C_WHT);
  gfxText(x + 2, y + 2, c, C_WHT, -1);
  gHitAdd(x - 1, y - 1, 13, 13, win, id, 0);
}

static void gTaskbar(int top) {
  int y = gfxH - GUI_BAR_H;
  gfxRect(0, y, gfxW, GUI_BAR_H, C_BLU);
  gShade(0, y, gfxW, 2, C_BLU, C_CYN);
  gfxRect(0, y + 1, 56, GUI_BAR_H - 1, C_GRN);           // start button, rounded on the right
  gfxRect(54, y + 1, 2, 2, C_BLU); gfxRect(52, y + 1, 2, 1, C_BLU);
  gfxRect(54, gfxH - 2, 2, 2, C_BLU); gfxRect(52, gfxH - 1, 2, 1, C_BLU);
  gShadowTxt(9, y + 5, "start", C_WHT);
  gfxText(10, y + 5, "start", C_WHT, -1);                // twice, one pixel apart: bold
  gHitAdd(0, y, 56, GUI_BAR_H, 255, 3, 0);

  GpsInfo g;
  sys_gpsinfo(&g);
  char tm[16];
  if (g.timeValid) snprintf(tm, sizeof(tm), "%02d:%02d", g.h, g.mi);
  else { unsigned long sec = sys_uptime() / 1000; snprintf(tm, sizeof(tm), "%lu:%02lu", sec / 3600, (sec / 60) % 60); }
  int trayW = (int)strlen(tm) * 8 + 24;
  gfxRect(gfxW - trayW, y + 1, trayW, GUI_BAR_H - 1, C_CYN);
  bool up = WiFi.status() == WL_CONNECTED;               // signal bars
  for (int i = 0; i < 3; i++) gfxRect(gfxW - trayW + 4 + i * 4, y + 12 - i * 3, 3, 2 + i * 3, up ? C_BLK : C_WHT);
  gfxText(gfxW - trayW + 19, y + 5, tm, C_BLK, -1);

  if (!gNz) return;
  int slot = (gfxW - 60 - trayW - 2) / (gNz > 3 ? gNz : 3);
  if (slot > 100) slot = 100;
  int x = 60;
  for (int i = 0; i < GUI_MAXWIN; i++) {                 // slot order, so the buttons do not jump around
    if (!gWin[i].used) continue;
    bool act = i == top;
    gfxRect(x, y + 3, slot - 2, GUI_BAR_H - 5, act ? C_WHT : C_CYN);
    gTxt(x + 3, y + 6, gTitle(gWin[i]), act ? C_BLU : C_BLK, -1, (slot - 6) / 8);
    gHitAdd(x, y + 1, slot - 2, GUI_BAR_H - 1, 255, 2, i);
    x += slot;
  }
}

static const char* const gMenuName[9] = { "Files", "Editor", "Settings", "GPS", "Apps", "Terminal", "Pager", "Tasks", "Turn Off..." };
static const uint8_t gMenuId[9] = { 0, 1, 2, 3, 4, 5, 7, 8, 6 };     // what gLaunch() is given

static void gStartMenu() {
  int y = gfxH - GUI_BAR_H - GUI_MENU_H;
  gfxRect(0, y, GUI_MENU_W, GUI_MENU_H, C_WHT);
  gfxRect(0, y, GUI_MENU_W, 20, C_BLU);
  gShade(0, y + 18, GUI_MENU_W, 2, C_BLU, C_CYN);
  gShadowTxt(8, y + 6, "KoaOS", C_WHT);
  gfxFrame(0, y, GUI_MENU_W, GUI_MENU_H, C_BLU);
  for (int i = 0; i < 9; i++) {
    int yy = y + 21 + i * 14 + (i == 8 ? 3 : 0);
    if (i == 8) gfxRect(1, yy - 2, GUI_MENU_W - 2, 1, C_BLU);
    if (i == gSel) gfxRect(1, yy, GUI_MENU_W - 2, 13, C_BLU);
    gfxRect(8, yy + 3, 7, 7, i == 8 ? C_RED : C_GRN);
    gfxText(22, yy + 3, gMenuName[i], i == gSel ? C_WHT : C_BLK, -1);
    gHitAdd(0, yy, GUI_MENU_W, 14, 254, 4, gMenuId[i]);
  }
}

static void gPaint() {
  gNhit = 0;
  gShade(0, 0, gfxW, gfxH, C_BLU, C_CYN);
  int perCol = (gfxH - GUI_BAR_H - 4) / 40;
  if (perCol < 1) perCol = 1;
  for (int i = 0; i < GUI_NICON; i++) {
    int x = 2 + (i / perCol) * 70, y = 4 + (i % perCol) * 40;
    bool sel = i == gIcon && gTop() < 0;
    gIconPic(i, x + 22, y);
    const char* n = i == 5 ? "Term" : gIconName[i];
    int w = strlen(n) * 8, tx = x + 34 - w / 2;
    if (sel) { gfxRect(tx - 2, y + 24, w + 4, 11, C_BLU); gfxText(tx, y + 26, n, C_WHT, -1); }
    else gShadowTxt(tx, y + 26, n, C_WHT);
    gHitAdd(x, y, 68, 37, 255, 1, i);
  }
  int top = gTop();
  for (int z = 0; z < gNz; z++) {
    int i = gZ[z];
    GWin& w = gWin[i];
    if (w.mini) continue;
    bool act = i == top;
    gfxRect(w.x, w.y, w.w, w.h, C_WHT);
    gfxFrame(w.x, w.y, w.w, w.h, act ? C_BLU : C_CYN);
    gfxFrame(w.x + 1, w.y + 1, w.w - 2, w.h - 2, act ? C_BLU : C_CYN);
    if (act) { gfxRect(w.x + 1, w.y + 1, w.w - 2, GUI_TITLE_H, C_BLU); gShade(w.x + 2, w.y + 1, w.w - 4, 3, C_BLU, C_CYN); }
    else gShade(w.x + 2, w.y + 1, w.w - 4, GUI_TITLE_H, C_CYN, C_WHT);
    gfxRect(w.x, w.y, 2, 1, C_BLK); gfxRect(w.x + w.w - 2, w.y, 2, 1, C_BLK);          // rounded top corners
    gfxPix(w.x, w.y + 1, C_BLK); gfxPix(w.x + w.w - 1, w.y + 1, C_BLK);
    gTxt(w.x + 6, w.y + 4, gTitle(w), act ? C_WHT : C_BLK, -1, (w.w - 40) / 8);
    gTitleBtn(w.x + w.w - 28, w.y + 2, "_", C_BLU, i, 251);
    gTitleBtn(w.x + w.w - 15, w.y + 2, "x", C_RED, i, 250);
    switch (w.kind) {
      case WK_FILES: fmDraw(i, (GFiles*)w.st); break;
      case WK_EDIT:  edDraw(i, (GEdit*)w.st);  break;
      case WK_SET:   stDraw(i, (GSet*)w.st);   break;
      case WK_PAGER: pgDraw(i, (GPager*)w.st); break;
      case WK_TASKS: tkDraw(i, (GTasks*)w.st); break;
      case WK_GPS:   gpsDraw(i);               break;
      case WK_APPS:  apDraw(i, (GApps*)w.st);  break;
      case WK_POWER: pwDraw(i);                break;
      case WK_TERM:  gTermDraw(w, (GTerm*)w.st, act); break;
      case WK_APP:   gAppDraw(i, (GApp*)w.st, act); break;
    }
  }
  gTaskbar(top);
  if (gStart) gStartMenu();
}

// ----- screen: the scene is composed in gBuf, copied out, then the pointer is drawn on the screen only -----
static void gCopy(int x, int y, int w, int h) {
  uint8_t* f = (uint8_t*)gfxFb;
  if (!f || !gBuf) return;
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x1 > gfxW) x1 = gfxW;
  if (y1 > gfxH) y1 = gfxH;
  if (x >= x1) return;
  int st = gfxW / 2, a = x >> 1, b = (x1 + 1) >> 1;
  for (int yy = y; yy < y1; yy++)                        // write only rows that differ: less PSRAM traffic for the video to fight
    if (memcmp(f + yy * st + a, gBuf + yy * st + a, b - a)) memcpy(f + yy * st + a, gBuf + yy * st + a, b - a);
}
static void gPointer() {
  static const uint8_t shape[11] = { 0x01, 0x03, 0x07, 0x0F, 0x1F, 0x3F, 0x7F, 0x1F, 0x1B, 0x30, 0x30 };
  gfxBack = nullptr;                                    // straight to the screen
  if (gDrag >= 0) gfxFrame(gOx, gOy, gWin[gDrag].w, gWin[gDrag].h, C_YEL);
  if (gPtr && gMouse.present)
    for (int y = 0; y < 11; y++)
      for (int x = 0; x < 8; x++)
        if (shape[y] & (1 << x)) {
          bool edge = !(x && y < 10 && (shape[y] & (1 << (x + 1))) && (y == 0 || (shape[y - 1] & (1 << x))));
          gfxPix(gMx + x, gMy + y, edge ? C_BLK : C_WHT);
        }
  gfxBack = gBuf;
}
// restores what the pointer and drag outline covered
static void gErase(int mx, int my, int ox, int oy) {
  gCopy(mx, my, 9, 12);
  if (gDrag >= 0) {
    int w = gWin[gDrag].w, h = gWin[gDrag].h;
    gCopy(ox, oy, w, 1); gCopy(ox, oy + h - 1, w, 1);
    gCopy(ox, oy, 1, h); gCopy(ox + w - 1, oy, 1, h);
  }
}
static void gShow() {
  gfxBack = gBuf;
  gPaint();
  gCopy(0, 0, gfxW, gfxH);
  gPointer();
  gDirty = false;
}

// ================= mouse =================
static void gMouseStart() {
  static const int pins[2] = { KOA_MOUSE_CLK, KOA_MOUSE_DATA };
  xSemaphoreTake(resMx, portMAX_DELAY);
  int rc = kio_claim_set_sys(&ioPins, pins, 2, GUI_MOUSE_PID, KP_GPIO);
  xSemaphoreGive(resMx);
  gMouseOwned = rc == KE_OK;
  if (gMouseOwned) gMouse.begin();
  else kprintf("gui: mouse pins busy (RCA on?), keyboard only\n");
}
static void gMouseStop() {
  if (!gMouseOwned) return;
  gMouse.end();
  xSemaphoreTake(resMx, portMAX_DELAY);
  ioPinsRelease(GUI_MOUSE_PID, KP_GPIO);
  xSemaphoreGive(resMx);
  gMouseOwned = false;
}

static void gPress() {
  bool inMenu = gStart && gMx < GUI_MENU_W && gMy >= gfxH - GUI_BAR_H - GUI_MENU_H && gMy < gfxH - GUI_BAR_H;
  int win = inMenu ? 254 : 255;                         // the start menu, else the topmost window under the pointer
  if (!inMenu && gMy < gfxH - GUI_BAR_H)
    for (int z = gNz - 1; z >= 0; z--) {
      GWin& w = gWin[gZ[z]];
      if (!w.mini && gMx >= w.x && gMx < w.x + w.w && gMy >= w.y && gMy < w.y + w.h) { win = gZ[z]; break; }
    }
  int id = -1, arg = 0;
  for (int i = gNhit - 1; i >= 0; i--) {
    GHit& h = gHit[i];
    if (h.win == win && gMx >= h.x && gMx < h.x + h.w && gMy >= h.y && gMy < h.y + h.h) { id = h.id; arg = h.arg; break; }
  }
  gDirty = true;
  if (inMenu) { if (id == 4) { gStart = false; gLaunch(arg); } return; }
  bool wasOpen = gStart;
  gStart = false;                                       // any click outside closes the menu
  if (win == 255) {
    if (id == 3) { gStart = !wasOpen; gSel = 0; }
    else if (id == 1) { gIcon = arg; gLaunch(arg); }
    else if (id == 2) {
      if (gTop() == arg) gWin[arg].mini = true; else gRaise(arg);
    }
    return;
  }
  GWin& w = gWin[win];
  gRaise(win);
  if (id == 250) { gClose(win); return; }
  if (id == 251) { w.mini = true; return; }
  if (gMy < w.y + GUI_TITLE_H + 1) { gDrag = win; gDx = gMx - w.x; gDy = gMy - w.y; gOx = w.x; gOy = w.y; return; }
  if (id < 0) return;
  switch (w.kind) {
    case WK_FILES: fmClick((GFiles*)w.st, id, arg); break;
    case WK_EDIT:  edClick(win, (GEdit*)w.st, id, arg); break;
    case WK_SET:   stClick(win, (GSet*)w.st, id, arg); break;
    case WK_PAGER: pgClick((GPager*)w.st, id, arg); break;
    case WK_TASKS: { GTasks* g = (GTasks*)w.st; if (id == 1) g->sel = arg; else if (id == 2) tkEnd(g); } break;
    case WK_APP:   gAppClick((GApp*)w.st, id, arg); break;
    case WK_APPS:  { GApps* a = (GApps*)w.st; if (a->sel == arg) apRun(a); else a->sel = arg; } break;
    case WK_POWER: if (id == 1) gQuit = true; else if (id == 2) ESP.restart(); break;
  }
}

static void gMousePoll() {
  int dx, dy, btn;
  while (gMouseOwned && gMouse.poll(&dx, &dy, &btn)) {
    if (gfxW < 640) {                                   // half the travel on the small desktop, keeping the remainder
      gMxRem += dx; gMyRem += dy;
      dx = gMxRem / 2; dy = gMyRem / 2;
      gMxRem -= dx * 2; gMyRem -= dy * 2;
    }
    int omx = gMx, omy = gMy, oox = gOx, ooy = gOy;
    gMx = constrain(gMx + dx, 0, gfxW - 1);
    gMy = constrain(gMy + dy, 0, gfxH - 1);
    bool down = btn & 1, was = gBtn & 1;
    gBtn = btn;
    if (gDrag >= 0) { gOx = gMx - gDx; gOy = gMy - gDy; }
    if (gMx != omx || gMy != omy) { gErase(omx, omy, oox, ooy); gPointer(); }
    if (down && !was) gPress();
    else if (!down && was && gDrag >= 0) {
      gWin[gDrag].x = gOx; gWin[gDrag].y = gOy;
      gClamp(gWin[gDrag]);
      gDrag = -1; gDirty = true;
    }
    if (gDirty) return;                                 // repaint before reading clicks against stale hit areas
  }
}

static void gKey(int k) {
  int top = gTop();
  gDirty = true;
  if (gStart) {
    if (k == GK_UP) gSel = (gSel + 8) % 9;
    else if (k == GK_DOWN) gSel = (gSel + 1) % 9;
    else if (k == GK_ENTER) { gStart = false; gLaunch(gMenuId[gSel]); }
    else if (k == GK_ESC) gStart = false;
    return;
  }
  if (k == GK_ALT_TAB) { gCycle(); return; }
  if (k == GK_ALT_D) { for (int i = 0; i < GUI_MAXWIN; i++) gWin[i].mini = true; return; }
  if (top < 0) {
    if ((k == GK_LEFT || k == GK_UP) && gIcon > 0) gIcon--;
    else if ((k == GK_RIGHT || k == GK_DOWN) && gIcon < GUI_NICON - 1) gIcon++;
    else if (k == GK_ENTER) gLaunch(gIcon);
    else if (k == GK_ESC) { gStart = true; gSel = 0; }
    return;
  }
  GWin& w = gWin[top];
  bool boxed = (w.kind == WK_FILES && ((GFiles*)w.st)->mode) || (w.kind == WK_SET && ((GSet*)w.st)->state == 2);
  if (k == GK_ESC && !boxed) { gClose(top); return; }
  switch (w.kind) {
    case WK_FILES: fmKey((GFiles*)w.st, k); break;
    case WK_EDIT:  edKey(top, (GEdit*)w.st, k); break;
    case WK_SET:   stKey((GSet*)w.st, k); break;
    case WK_PAGER: pgKey((GPager*)w.st, k); break;
    case WK_TASKS: tkKey((GTasks*)w.st, k); break;
    case WK_APP:   gAppKey((GApp*)w.st, k); break;
    case WK_APPS:  {
      GApps* a = (GApps*)w.st;
      if (k == GK_UP && a->sel > 0) a->sel--;
      else if (k == GK_DOWN && a->sel < a->n - 1) a->sel++;
      else if (k == GK_ENTER) apRun(a);
    } break;
    case WK_POWER: if (k == 'e') gQuit = true; else if (k == 'r') ESP.restart(); break;
  }
}

// ================= leaving and resizing =================
static bool guiScreen(bool large) {
  gfxBack = nullptr;
  if (!vgaGfxBegin(large) && !(large && vgaGfxBegin(false))) return false;
  gfxBack = gBuf;
  return true;
}
static void guiSetSize(bool large) {
  guiLargeSet(large);
  gfxBack = nullptr;
  vgaGfxEnd();
  if (!guiScreen(large)) { gQuit = true; return; }
  gMx = gfxW / 2; gMy = gfxH / 2;
  for (int i = 0; i < GUI_MAXWIN; i++) if (gWin[i].used) gClamp(gWin[i]);
  gDirty = true;
}
// end every terminal window's programs (leaving the desktop)
static void gTermCloseAll() {
  awDesk = false;
  xSemaphoreTake(awMx, portMAX_DELAY);
  for (int i = 0; i < AW_WINS; i++) awDismiss(&awWin[i]);
  xSemaphoreGive(awMx);
  for (int i = 0; i < GUI_MAXWIN; i++)
    if (gWin[i].used && gWin[i].kind == WK_TERM) ttyHangup(((GTerm*)gWin[i].st)->t);
}

// the gui process was killed from outside: give back what procFinish does not know about
void guiKilled() {
  gfxBack = nullptr;
  gMouseStop();
  gTermCloseAll();
  for (int i = 0; i < GUI_MAXWIN; i++) {
    if (gWin[i].used && gWin[i].st) guiFree(gWin[i].st);
    gWin[i].used = false;
  }
  gNz = 0;
}

static bool guiStartScreen() {
  if (!gBuf) gBuf = (uint8_t*)guiAlloc(GUI_BUF_BYTES);  // back buffer, kept between runs
  return gBuf && guiScreen(guiLargeFlag());
}

static void guiRun() {
  memset(gWin, 0, sizeof(gWin));
  gNz = 0; gDrag = -1; gBtn = 0; gIcon = 0; gStart = false; gQuit = false; gDirty = true; gRunName[0] = 0;
  gMx = gfxW / 2; gMy = gfxH / 2;
  sys_ttyctl(TTY_RAW | TTY_NOSIG | TTY_NOSCREEN | TTY_GFX);
  gMouseStart();
  guiOled();
  resRelease(KC_DISPLAY);      // apps in windows may take the OLED
  awDesk = true;
  unsigned long termShown = 0;
  bool termPending = false;
  unsigned long last = millis(), shown = 0;
  while (!gQuit) {
    gMousePoll();
    for (int i = 0; i < GUI_MAXWIN; i++) if (gWin[i].used && gWin[i].kind == WK_SET) stTick((GSet*)gWin[i].st);
    if (millis() - last >= 1000) {                                       // repaint only if something on screen can have changed
      last = millis();
      unsigned long state = sys_uptime() / 60000 * 2 + (WiFi.status() == WL_CONNECTED);
      if (state != shown) { shown = state; gDirty = true; }
      for (int i = 0; i < GUI_MAXWIN; i++)
        if (gWin[i].used && !gWin[i].mini && (gWin[i].kind == WK_GPS || gWin[i].kind == WK_SET || gWin[i].kind == WK_TASKS)) gDirty = true;
    }
    if (gTermTick()) termPending = true;
    if (gAppSync()) termPending = true;
    {                                                // the link changed: repaint the pager; a file offer opens it
      static uint32_t linkSeen = 0;
      static bool offered = false;
      if (netOn() && netLink.changes != linkSeen) {
        linkSeen = netLink.changes;
        if (netLink.rx.state == 1 && !offered) gLaunch(7);
        offered = netLink.rx.state == 1;
        termPending = true;
      }
    }
    if (termPending && millis() - termShown > 60) { gDirty = true; termPending = false; termShown = millis(); }   // cap repaints
    if (gDirty && !gQuit) gShow();
    int top = gTop();
    if (top >= 0 && gWin[top].kind == WK_TERM && !gStart) gTermKeys(top);
    else {
      int k = guiKey(8);
      if (k != GK_NONE) gKey(k);
    }
    if (gRunName[0]) {
      char prog[sizeof(gRunName)];
      strlcpy(prog, gRunName, sizeof(prog));
      gRunName[0] = 0;
      gOpenTerm(prog, prog);
    }
  }
  for (int i = 0; i < GUI_MAXWIN; i++) if (gWin[i].used) {
    if (gWin[i].kind == WK_EDIT) ((GEdit*)gWin[i].st)->warned = true;   // Ctrl-C / Exit discards unsaved text
    gClose(i);
  }
  gMouseStop();
  gfxBack = nullptr;
}

int p_gui(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "boot")) {
    if (argc > 2 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
      guiBootSet(!strcmp(argv[2], "on"));
      prf("gui will %sstart at boot\n", !strcmp(argv[2], "on") ? "" : "not ");
    } else prf("gui at boot: %s   (gui boot on|off)\n", guiBootFlag() ? "on" : "off");
    return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "fb")) {
    if (argc > 2 && !strcmp(argv[2], "psram")) vgaFbWantPsram = true;
    else if (argc > 2 && !strcmp(argv[2], "ram")) vgaFbWantPsram = false;
    else if (argc > 2) { pr("usage: gui fb psram|ram\n"); return 1; }
    prf("gui framebuffer: %s (gui fb psram|ram; applies at the next gui start)\n", vgaFbWantPsram ? "PSRAM" : "internal RAM");
    if (vgaGfxActive()) prf("running now from: %s\n", vgaFbInPsram ? "PSRAM" : "internal RAM");
    return 0;
  }
  if (argc > 1) { pr("usage: gui | gui boot on|off | gui fb psram|ram\n"); return 1; }
  if (guiPid) { pr("gui: already running\n"); return 1; }
  bool ownVga = false, ownRca = false;
  if (!vgaActive() && !rcaActive()) {            // RCA or VGA running: the desktop goes to whichever it is. Neither: start the one chosen at boot
    const char* who = "?";
    if (rcaBootFlag()) {                         // `rca boot on` means composite is your display: the desktop starts there, never on VGA
      int r = rcaEnable(&who);
      if (r == KE_BUSY) { prf("gui: rca pins busy (held by %s, see: pins)\n", who); return 1; }
      if (r != KE_OK) { pr("gui: could not start the composite video driver\n"); return 1; }
      ownRca = true;
    } else {
      int r = vgaEnable(&who);
      if (r == KE_BUSY) { prf("gui: vga pins busy (held by %s, see: pins)\n", who); return 1; }
      if (r != KE_OK) { pr("gui: could not start the video driver\n"); return 1; }
      ownVga = true;
    }
  }
  guiPid = sys_getpid();
  if (!guiStartScreen()) {
    guiPid = 0;
    if (ownVga) vgaDisable();
    if (ownRca) rcaDisable();
    prf("gui: no room for the framebuffer (internal RAM: %lu free, largest block %lu)\n", vgaInternalFree(), vgaInternalLargest());
    if (!psramFound()) pr("gui: PSRAM did not start on this boot; press RST or run \"reboot\"\n");
    else pr(vgaFbWantPsram ? "gui: PSRAM allocation failed; try turning Wi-Fi or BLE off\n" : "gui: try \"gui fb psram\" (or turn Wi-Fi/BLE off) and retry\n");
    return 1;
  }
  guiRun();
  vgaGfxEnd();
  sys_ttyctl(0);
  guiPid = 0;
  if (ownVga) vgaDisable();
  if (ownRca) rcaDisable();
  pr("\x1b[2J\x1b[H");
  return 0;
}

#endif // gui available
#endif // KOA_GUI_H
