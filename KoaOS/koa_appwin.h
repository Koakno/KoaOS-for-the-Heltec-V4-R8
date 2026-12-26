// koa_appwin.h -- ABI 4: windows and widgets that apps own and the desktop draws. Portable (host-testable).
// The app side fills this model through host calls; koa_gui.h draws it and posts events back.
#ifndef KOA_APPWIN_H
#define KOA_APPWIN_H
#include <stdint.h>
#include <string.h>
#include "koaos_abi.h"

#define AW_WINS 2
#define AW_WIDGETS 12
#define AW_LISTS 4
#define AW_ROWS 120
#define AW_COLS 80
#define AW_TEXT 192
#define AW_EVENTS 8

struct AwWidget {
  uint8_t type;
  int16_t x, y, w, h;
  char text[AW_TEXT];            // label / button caption / what is typed in an input
  char sent[AW_TEXT];            // input: the last line submitted
  char (*row)[AW_COLS];          // list and log rows (ring)
  int n, first, sel, back;       // back: log rows scrolled up
};
struct AwWin {
  bool used, dismissed;
  int pid, w, h, nw, stdoutId;
  uint32_t gen;
  char title[24];
  AwWidget wd[AW_WIDGETS];
  char (*pool[AW_LISTS])[AW_COLS];   // row storage, kept with the slot and reused
  int nlist, col;                    // col: fill of the last stdout row (-1 = start a new one)
  int32_t ev[AW_EVENTS];
  int evHead, evTail;
  volatile bool changed;
};

static AwWin awWin[AW_WINS];
static volatile bool awDesk = false;   // the desktop is running
static uint32_t awGen = 0;

static void awCopy(char* d, const char* s, int n) { strncpy(d, s, n - 1); d[n - 1] = 0; }
static AwWin* awGet(int win, int pid) {
  if (win < 0 || win >= AW_WINS) return NULL;
  AwWin* a = &awWin[win];
  return (a->used && a->pid == pid && !a->dismissed) ? a : NULL;
}
static AwWidget* awW(AwWin* a, int id) { return (a && id >= 0 && id < a->nw) ? &a->wd[id] : NULL; }

static int awOpen(int pid, const char* title, int w, int h) {
  if (!awDesk) return KE_NOSYS;
  for (int i = 0; i < AW_WINS; i++) {
    AwWin* a = &awWin[i];
    if (a->used) continue;
    char (*keep[AW_LISTS])[AW_COLS];
    memcpy(keep, a->pool, sizeof(keep));
    memset(a, 0, sizeof(*a));
    memcpy(a->pool, keep, sizeof(keep));
    a->pid = pid; a->gen = ++awGen; a->stdoutId = -1; a->col = -1;
    a->w = w < 120 ? 120 : (w > 636 ? 636 : w);
    a->h = h < 60 ? 60 : (h > 440 ? 440 : h);
    awCopy(a->title, title, sizeof(a->title));
    a->used = true; a->changed = true;
    return i;
  }
  return KE_BUSY;
}
static int awClose(int win, int pid) {
  if (win < 0 || win >= AW_WINS || !awWin[win].used || awWin[win].pid != pid) return KE_NOENT;
  awWin[win].used = false;
  return KE_OK;
}
static void awDropPid(int pid) { for (int i = 0; i < AW_WINS; i++) if (awWin[i].used && awWin[i].pid == pid) awWin[i].used = false; }

// x/y below 0 count from the right/bottom; w/h of 0 or less stretch to that far from the right/bottom
static int awAdd(int win, int pid, int type, int x, int y, int w, int h, const char* text) {
  AwWin* a = awGet(win, pid);
  if (!a) return KE_NOENT;
  if (type < KW_LABEL || type > KW_INPUT) return KE_INVAL;
  if (a->nw >= AW_WIDGETS) return KE_NOMEM;
  AwWidget* d = &a->wd[a->nw];
  memset(d, 0, sizeof(*d));
  if (type == KW_LIST || type == KW_LOG) {
    if (a->nlist >= AW_LISTS) return KE_NOMEM;
    if (!a->pool[a->nlist]) a->pool[a->nlist] = (char (*)[AW_COLS])AW_ALLOC(AW_ROWS * AW_COLS);
    if (!a->pool[a->nlist]) return KE_NOMEM;
    d->row = a->pool[a->nlist++];
  }
  if (x < 0) x += a->w;
  if (y < 0) y += a->h;
  if (w <= 0) w += a->w - x;
  if (h <= 0) h += a->h - y;
  if (x < 0 || y < 0 || w < 8 || h < 10 || x + w > a->w || y + h > a->h) { if (d->row) a->nlist--; return KE_INVAL; }
  d->type = type; d->x = x; d->y = y; d->w = w; d->h = h; d->sel = -1;
  awCopy(d->text, text, AW_TEXT);
  a->changed = true;
  return a->nw++;
}
static int awSet(int win, int pid, int id, const char* text) {
  AwWin* a = awGet(win, pid); AwWidget* d = awW(a, id);
  if (!d) return KE_NOENT;
  awCopy(d->text, text, AW_TEXT); a->changed = true;
  return KE_OK;
}
static int awText(int win, int pid, int id, char* out, int max) {
  AwWin* a = awGet(win, pid); AwWidget* d = awW(a, id);
  if (!d) return KE_NOENT;
  if (max < 1) return KE_INVAL;
  awCopy(out, d->type == KW_INPUT ? d->sent : d->text, max);
  return (int)strlen(out);
}
static char* awRow(AwWidget* d, int i) { return d->row[(d->first + i) % AW_ROWS]; }
static char* awPush(AwWidget* d) {
  if (d->n < AW_ROWS) d->n++;
  else { d->first = (d->first + 1) % AW_ROWS; if (d->sel >= 0) d->sel--; }
  if (d->back && d->back < d->n - 1) d->back++;
  char* r = awRow(d, d->n - 1);
  r[0] = 0;
  return r;
}
static int awCols(const AwWidget* d) { int c = (d->w - 6) / 8; return c < 1 ? 1 : (c > AW_COLS - 1 ? AW_COLS - 1 : c); }
// appends bytes to a log, wrapping at its width; *col carries a partial line between calls
static void awFeed(AwWidget* d, const char* s, int n, int* col) {
  int cols = awCols(d);
  for (int i = 0; i < n; i++) {
    unsigned char c = s[i];
    if (c == '\r') continue;
    if (c == '\n') { if (*col < 0) awPush(d); *col = -1; continue; }
    if ((c & 0xC0) == 0x80) continue;
    if (c < 32 || c > 126) c = c == '\t' ? ' ' : '?';
    if (*col < 0 || *col >= cols) { awPush(d); *col = 0; }
    char* r = awRow(d, d->n - 1);
    r[*col] = c; r[++*col] = 0;
  }
}
static int awListAdd(int win, int pid, int id, const char* text) {
  AwWin* a = awGet(win, pid); AwWidget* d = awW(a, id);
  if (!d || !d->row) return KE_NOENT;
  if (d->type == KW_LOG) { int col = -1; awFeed(d, text, (int)strlen(text), &col); if (col < 0 && !*text) awPush(d); a->col = -1; }
  else awCopy(awPush(d), text, AW_COLS);
  a->changed = true;
  return KE_OK;
}
static int awListClear(int win, int pid, int id) {
  AwWin* a = awGet(win, pid); AwWidget* d = awW(a, id);
  if (!d || !d->row) return KE_NOENT;
  d->n = d->first = d->back = 0; d->sel = -1; a->changed = true;
  if (id == a->stdoutId) a->col = -1;
  return KE_OK;
}
static int awListSelect(int win, int pid, int id, int i) {
  AwWin* a = awGet(win, pid); AwWidget* d = awW(a, id);
  if (!d || !d->row) return KE_NOENT;
  d->sel = (i >= 0 && i < d->n) ? i : -1; a->changed = true;
  return KE_OK;
}
static int awStdout(int win, int pid, int id) {
  AwWin* a = awGet(win, pid); AwWidget* d = awW(a, id);
  if (!d || d->type != KW_LOG) return KE_INVAL;
  a->stdoutId = id;
  return KE_OK;
}
static bool awCapture(int pid, const char* s, int n) {   // the app's stdout, if it asked for it
  for (int i = 0; i < AW_WINS; i++) {
    AwWin* a = awGet(i, pid);
    if (a && a->stdoutId >= 0) { awFeed(&a->wd[a->stdoutId], s, n, &a->col); a->changed = true; return true; }
  }
  return false;
}
static void awPost(AwWin* a, int type, int id, int value) {
  int next = (a->evHead + 1) % AW_EVENTS;
  if (next == a->evTail) return;
  a->ev[a->evHead] = (int32_t)((type << 24) | ((id & 0xFF) << 16) | (value & 0xFFFF));
  a->evHead = next;
}
// next event: 0 = none yet, KE_NOENT = the window is gone
static int32_t awNext(int win, int pid) {
  if (win < 0 || win >= AW_WINS || !awWin[win].used || awWin[win].pid != pid) return KE_NOENT;
  AwWin* a = &awWin[win];
  if (a->evTail != a->evHead) { int32_t e = a->ev[a->evTail]; a->evTail = (a->evTail + 1) % AW_EVENTS; return e; }
  return a->dismissed ? KE_NOENT : 0;
}
static void awDismiss(AwWin* a) { if (a->used && !a->dismissed) { awPost(a, KEV_CLOSE, 0, 0); a->dismissed = true; } }
#endif
