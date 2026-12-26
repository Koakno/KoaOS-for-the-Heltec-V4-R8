/*
 * koa_gfx.h -- tiny 2D drawing library for the VGA graphics mode (portable C++, no hardware calls, tested on a PC)
 *
 * Palette: a pixel is a 4 bit palette INDEX (0..15), not a color. Entries 0..7 are the eight pure colors (bit0=R bit1=G bit2=B, C_BLK..C_WHT);
 * entries 8..15 are UI roles (C_NAVY ... C_CHAR). Each output has its own table: VGA and the experimental RCA color mode use gfxPalRgb[]
 * (index -> 3 bit RGB, the nearest pure color), monochrome RCA uses gfxPalGray[] (index -> brightness 0..255, see rcaGenInit in koa_rcagen.h).
 * So one set of role colors works on both: a role can be navy-ish on VGA and a distinct gray on the composite output.
 *
 * Framebuffer: 320x240, 4 bits per pixel (two pixels per byte, low nibble = left pixel), 38,400 bytes (internal RAM on the V4, PSRAM by default on the V4-R8; see koa_vga.h).
 * The VGA driver doubles every pixel to 640x480. Only 3 bits reach the pins (bit0=R bit1=G bit2=B): the palette table picks them.
 * All calls are safe when no framebuffer exists (they do nothing), so a stray draw can never crash.
 */
#ifndef KOA_GFX_H
#define KOA_GFX_H
#include <stdint.h>
#include <string.h>
#include "koa_font.h"

#define GFX_W      320
#define GFX_H      240
#define GFX_STRIDE (GFX_W / 2)
#define GFX_BYTES  (GFX_STRIDE * GFX_H)

enum { C_BLK = 0, C_RED, C_GRN, C_YEL, C_BLU, C_MAG, C_CYN, C_WHT,
       C_NAVY = 8,   // desktop background
       C_STEEL,      // taskbar, idle task buttons
       C_LIME,       // Start button, GPS
       C_ORNG,       // accents, APRS
       C_SKY,        // hints, System
       C_GOLD,       // focus outline, Files
       C_GRAY,       // disabled text, borders
       C_CHAR };     // near-black panel
#define GFX_NCOL 16
// Index -> 3 bit RGB for VGA (and RCA color mode): the nearest of the 8 pure colors. Plain (non-const) arrays so they live in DRAM:
// the video callbacks read them in interrupt context.
static uint8_t gfxPalRgb[GFX_NCOL]  = { 0, 1, 2, 3, 4, 5, 6, 7,   4, 4, 2, 1, 6, 3, 7, 0 };
// Index -> brightness target (0..255) for monochrome RCA. Only entries 8..15 are used: 0..7 keep the fixed RCA_LEVELS of koa_rcagen.h.
static uint8_t gfxPalGray[GFX_NCOL] = { 0, 0, 0, 0, 0, 0, 0, 0,   43, 100, 130, 165, 200, 215, 115, 12 };

static uint8_t* volatile gfxFb = nullptr;       // set by vgaGfxBegin(), cleared by vgaGfxEnd()
static uint8_t* volatile gfxBack = nullptr;     // when set, drawing goes here instead (the desktop's back buffer)
static volatile int gfxW = GFX_W, gfxH = GFX_H; // size right now: 320x240, or 640x480 for the large desktop (VGA only)
static inline uint8_t* gfxDst() { uint8_t* b = gfxBack; return b ? b : (uint8_t*)gfxFb; }

static inline void gfxPix(int x, int y, int c) {
  uint8_t* f = gfxDst();
  if (!f || (unsigned)x >= (unsigned)gfxW || (unsigned)y >= (unsigned)gfxH) return;
  uint8_t* p = f + y * (gfxW / 2) + (x >> 1);
  if (x & 1) *p = (uint8_t)((*p & 0x0F) | ((c & 15) << 4));
  else       *p = (uint8_t)((*p & 0xF0) | (c & 15));
}

static void gfxFill(int c) {
  uint8_t* f = gfxDst();
  if (f) memset(f, (c & 15) * 0x11, (gfxW / 2) * gfxH);
}

static void gfxRect(int x, int y, int w, int h, int c) {
  uint8_t* f = gfxDst();
  if (!f) return;
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x1 > gfxW) x1 = gfxW;
  if (y1 > gfxH) y1 = gfxH;
  if (x >= x1) return;
  for (int yy = y; yy < y1; yy++) {                     // whole bytes at once, single nibbles only at the ends
    uint8_t* p = f + yy * (gfxW / 2);
    int a = x, b = x1;
    if (a & 1) { p[a >> 1] = (uint8_t)((p[a >> 1] & 0x0F) | ((c & 15) << 4)); a++; }
    if ((b & 1) && b > a) { b--; p[b >> 1] = (uint8_t)((p[b >> 1] & 0xF0) | (c & 15)); }
    if (b > a) memset(p + (a >> 1), (c & 15) * 0x11, (b - a) >> 1);
  }
}

static void gfxFrame(int x, int y, int w, int h, int c) {
  gfxRect(x, y, w, 1, c); gfxRect(x, y + h - 1, w, 1, c);
  gfxRect(x, y, 1, h, c); gfxRect(x + w - 1, y, 1, h, c);
}

static void gfxLine(int x0, int y0, int x1, int y1, int c) {      // Bresenham
  int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    gfxPix(x0, y0, c);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

static void gfxCircle(int cx, int cy, int r, int c, bool fill) {
  for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {
    int d = x * x + y * y;
    if (fill ? d <= r * r : (d <= r * r && d >= (r - 1) * (r - 1))) gfxPix(cx + x, cy + y, c);
  }
}

// one 8x8 character, scaled s times. bg < 0 = transparent
static void gfxChar(int x, int y, char ch, int fg, int bg, int s = 1) {
  int i = (int)(unsigned char)ch - 32;
  if ((unsigned)i > 94) i = 0;
  for (int row = 0; row < 8; row++) {
    uint8_t bits = vgaFont[i][row];
    for (int col = 0; col < 8; col++) {
      bool on = (bits >> col) & 1;
      int c = on ? fg : bg;
      if (c < 0) continue;
      if (s == 1) gfxPix(x + col, y + row, c);
      else gfxRect(x + col * s, y + row * s, s, s, c);
    }
  }
}

// text; returns the x after the last character. max < 0 = whole string
static int gfxText(int x, int y, const char* t, int fg, int bg = -1, int s = 1, int max = -1) {
  for (int n = 0; *t && (max < 0 || n < max); t++, n++, x += 8 * s) gfxChar(x, y, *t, fg, bg, s);
  return x;
}

// 3D-ish button/panel with a 1px black frame and a white/black bevel
static void gfxPanel(int x, int y, int w, int h, int fill) {
  gfxRect(x, y, w, h, fill);
  gfxFrame(x, y, w, h, C_BLK);
}

#endif
