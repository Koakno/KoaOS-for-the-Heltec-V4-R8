// koa_term.h -- per-terminal state, and a small VT100 screen with scrollback for terminals shown in windows.
#ifndef KOA_TERM_H
#define KOA_TERM_H
#include <stdint.h>
#include <string.h>

#define KT_COLS 80           // array stride; a window may use fewer
#define KT_LINES 300         // screen + scrollback
#define KT_MAXWINTTY 4

struct KTerm {
  int cols, rows;
  int top;                   // ring index of the first screen line
  int hist;                  // lines of scrollback available
  int view;                  // lines scrolled back (0 = live)
  int cx, cy, esc, np;
  int par[4];
  uint8_t attr;              // fg in bits 0-2, bg in bits 4-6 (bit0=R bit1=G bit2=B, same order as ANSI)
  volatile bool changed;
  char ch[KT_LINES][KT_COLS];
  uint8_t at[KT_LINES][KT_COLS];
};

static inline int ktLine(const KTerm* t, int y) { return (t->top + y + KT_LINES) % KT_LINES; }
static void ktBlank(KTerm* t, int y, int x0, int x1) {
  int l = ktLine(t, y);
  for (int x = x0; x < x1; x++) { t->ch[l][x] = ' '; t->at[l][x] = 7; }
}
static void ktInit(KTerm* t, int cols, int rows) {
  memset(t, 0, sizeof(*t));
  t->cols = cols > KT_COLS ? KT_COLS : cols; t->rows = rows; t->attr = 7; t->changed = true;
  for (int y = 0; y < rows; y++) ktBlank(t, y, 0, KT_COLS);
}
static void ktLineFeed(KTerm* t) {
  if (t->cy < t->rows - 1) { t->cy++; return; }
  t->top = (t->top + 1) % KT_LINES;
  if (t->hist < KT_LINES - t->rows) t->hist++;
  if (t->view && t->view < t->hist) t->view++;          // stay on the same text while scrolled back
  ktBlank(t, t->rows - 1, 0, KT_COLS);
}
static void ktCsi(KTerm* t, char c) {
  int a = t->par[0], n = a ? a : 1;
  switch (c) {
    case 'H': case 'f': t->cy = (a ? a : 1) - 1; t->cx = (t->par[1] ? t->par[1] : 1) - 1; break;
    case 'A': t->cy -= n; break;
    case 'B': t->cy += n; break;
    case 'C': t->cx += n; break;
    case 'D': t->cx -= n; break;
    case 'J':
      if (a == 2 || a == 3) { for (int y = 0; y < t->rows; y++) ktBlank(t, y, 0, KT_COLS); t->cx = t->cy = 0; }
      else if (a == 0) { ktBlank(t, t->cy, t->cx, KT_COLS); for (int y = t->cy + 1; y < t->rows; y++) ktBlank(t, y, 0, KT_COLS); }
      break;
    case 'K': ktBlank(t, t->cy, a == 0 ? t->cx : 0, a == 1 ? t->cx + 1 : KT_COLS); break;
    case 'm':
      for (int i = 0; i <= t->np && i < 4; i++) {
        int v = t->par[i];
        if (v == 0) t->attr = 7;
        else if (v == 7) t->attr = 0x70;
        else if (v >= 30 && v <= 37) t->attr = (t->attr & 0x70) | (v - 30);
        else if (v >= 90 && v <= 97) t->attr = (t->attr & 0x70) | (v - 90);
        else if (v == 39) t->attr = (t->attr & 0x70) | 7;
        else if (v >= 40 && v <= 47) t->attr = (t->attr & 7) | ((v - 40) << 4);
        else if (v == 49) t->attr &= 7;
      }
      break;
  }
  if (t->cx < 0) t->cx = 0;
  if (t->cy < 0) t->cy = 0;
  if (t->cx >= t->cols) t->cx = t->cols - 1;
  if (t->cy >= t->rows) t->cy = t->rows - 1;
}
static void ktPut(KTerm* t, char c) {
  t->changed = true;
  if (t->esc == 1) { if (c == '[') { t->esc = 2; t->np = 0; memset(t->par, 0, sizeof(t->par)); } else t->esc = 0; return; }
  if (t->esc == 2) {
    if (c >= '0' && c <= '9') { if (t->np < 4 && t->par[t->np] < 1000) t->par[t->np] = t->par[t->np] * 10 + c - '0'; }
    else if (c == ';') { if (t->np < 4) t->np++; }
    else if (c >= 0x40) { t->esc = 0; ktCsi(t, c); }
    return;                                             // '?' and friends are skipped
  }
  if (c == 27) { t->esc = 1; return; }
  if (c == '\r') { t->cx = 0; return; }
  if (c == '\n') { t->cx = 0; ktLineFeed(t); return; }
  if (c == '\b') { if (t->cx) t->cx--; return; }
  if (c == '\t') { do ktPut(t, ' '); while (t->cx % 8 && t->cx < t->cols); return; }
  if ((uint8_t)c < 32) return;
  if ((uint8_t)c >= 127) { if (((uint8_t)c & 0xC0) == 0x80) return; c = '?'; }   // one mark per UTF-8 character
  if (t->cx >= t->cols) { t->cx = 0; ktLineFeed(t); }
  int l = ktLine(t, t->cy);
  t->ch[l][t->cx] = c; t->at[l][t->cx] = t->attr; t->cx++;
}
static void ktScroll(KTerm* t, int d) {
  t->view += d;
  if (t->view > t->hist) t->view = t->hist;
  if (t->view < 0) t->view = 0;
  t->changed = true;
}
#endif
