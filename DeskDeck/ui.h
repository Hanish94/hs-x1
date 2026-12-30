// Copyright (c) 2026 Hanish Singh. SPDX-License-Identifier: MIT
// ============================================================================
//  DESK DECK - ui.h
//  Everything you see and touch: drawing, screens, navigation, auto switch.
//  No Wi-Fi or hardware code lives here (that is in DeskDeck.ino).
// ============================================================================
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "fonts.h"
#include "version.h"

// ---------------------------------------------------------------- shared data
#define NA (-32768)            // "this PC does not report that value"
#define MAX_CORES 32
#define HIST_N 150             // 150 points x 2 s = 5 minutes
#define PULSE_N 64
#define MAX_NETS 5
#define MAX_PLACES 5

struct PcData {
  char pc[24], cpu[40], gpu[40], ram[40];
  int cu, ct, cc, cp, cf;                 // CPU load %, temp, MHz, W, fan rpm
  int gu, gt, gc, gp, gf, gh, gm, gmc;    // GPU load, temp, MHz, W, fan, hotspot, mem temp, mem MHz
  int vu, vt, ru, rt, fps;                // VRAM used/total MB, RAM used/total MB, FPS
  int cpk, gpk;                           // learned power peaks (graph scale)
  int cores; uint8_t core[MAX_CORES];
  int apps; char app[3][20]; int appMB[3];
  int drives; char drv[6][4]; int drvU[6], drvT[6];   // GB
};
struct Wx {
  bool ok; int temp, hum, wind, code, day;
  int hour0; int8_t hourly[25]; int hours;
  int dMin[3], dMax[3], dCode[3], dDay[3], dNum[3], days;
};
struct Net   { char ssid[33]; char pass[65]; };
struct Place { char name[28]; char region[40]; float lat, lon; };
struct Settings {
  uint32_t magic;
  uint8_t autoBright, dayLevel, nightLevel, autoSwitch, waitSec, nightOn, nightStart, nightEnd, theme, nets, places, place;
  Net net[MAX_NETS]; Place pl[MAX_PLACES];
  float cx0, cx1, cy0, cy1;               // touch calibration
};
struct ClockNow { bool ok; int h, m, s, wday, mday, mon, year; };

static PcData  pc;
static Wx      wx;
static Settings cfg;
static ClockNow clk;

// live status, written by DeskDeck.ino
static volatile bool wifiUp = false;
static volatile int  wifiRssi = -100;
static char wifiName[33] = "";
static char qrText[96] = "";             // what the QR screen shows
static volatile int joinState = 0;       // 0 waiting, 1 trying, 2 connected, 3 wrong password, 4 failed
static volatile int cityState = 0;       // 0 idle, 1 searching, 2 found, 3 failed
static Place guess;                      // city found from the internet connection
static char pairCode[8] = "", pairName[24] = "";
static uint32_t pcLast = 0;              // millis() of last PC data, 0 = never

// software update, written by update.h
enum { U_IDLE, U_CHECK, U_LATEST, U_READY, U_LOAD, U_DONE, U_FAIL };
static volatile int upState = U_IDLE, upPct = 0;
static int  upSize = 0;
static char upNew[12] = "", upNote[96] = "";
static const char* volatile upMsg = "";

// jobs DeskDeck.ino must provide
void hookSave();
void hookWifiPortal(bool on);
void hookWifiJoin(int i);
void hookWifiForget(int i);
void hookCityPortal(bool on);
void hookCityDetect();
void hookWeatherNow();
void hookRestart();
void hookFactoryReset();
void hookPairCancel();
void hookUpdateCheck();
void hookUpdateInstall();

// ---------------------------------------------------------------- colours
typedef uint16_t col_t;
#define C565(r,g,b) ((col_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
static const col_t cBLK = 0, cWHT = C565(240,244,248), cGRY = C565(128,138,150), cDIM = C565(48,54,62),
  cGRN = C565(40,220,110), cYEL = C565(255,214,40), cRED = C565(255,64,56), cORG = C565(255,150,30), cOFF = C565(70,78,88);
struct Theme { const char* name; col_t line, title, cool, p1, p2, soft, card, btn; };
static const Theme THEMES[3] = {
  { "Classic", C565(0,190,214),   C565(255,204,70),  C565(0,214,240),   cRED,               cORG,               C565(150,226,238), C565(6,12,18),  C565(18,40,50) },
  { "Neon",    C565(170,70,255),  C565(255,110,220), C565(190,110,255), C565(255,60,170),   C565(120,150,255),  C565(226,190,255), C565(14,6,24),  C565(40,20,60) },
  { "Stealth", C565(120,126,134), C565(235,238,242), C565(214,220,226), C565(255,140,40),   C565(214,220,226),  C565(190,196,204), C565(12,13,15), C565(34,36,40) } };
static const Theme* th = &THEMES[0];

// ---------------------------------------------------------------- drawing
// The screen is drawn in 8 strips of 40 rows. That needs little memory and never flickers.
#define SCR_W 240
#define SCR_H 320
#define BAND_H 40
static uint16_t band[SCR_W * BAND_H];
static int bandY = 0;
static int offY = 0;                      // moves everything drawn next, up or down

static inline col_t mix(col_t bg, col_t fg, int a) {   // a = 0..255
  if (a >= 255) return fg;
  if (a <= 0) return bg;
  int r = bg >> 11, g = (bg >> 5) & 63, b = bg & 31;
  r += (((fg >> 11) - r) * a) / 255; g += ((((fg >> 5) & 63) - g) * a) / 255; b += (((fg & 31) - b) * a) / 255;
  return (col_t)((r << 11) | (g << 5) | b);
}
static inline void px(int x, int y, col_t c, int a) {
  y -= bandY;
  if (x < 0 || x >= SCR_W || y < 0 || y >= BAND_H || a <= 0) return;
  uint16_t* p = band + y * SCR_W + x; *p = mix(*p, c, a);
}
static inline bool offBand(int y0, int y1) { return y1 < bandY || y0 >= bandY + BAND_H; }
static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline int cov(float d) { return (int)(clampf(d, 0.f, 1.f) * 255.f); }

static void rect(int x, int y, int w, int h, col_t c) {
  y += offY;
  int x0 = clampi(x, 0, SCR_W), x1 = clampi(x + w, 0, SCR_W);
  int y0 = clampi(y, bandY, bandY + BAND_H), y1 = clampi(y + h, bandY, bandY + BAND_H);
  for (int j = y0; j < y1; j++) { uint16_t* p = band + (j - bandY) * SCR_W; for (int i = x0; i < x1; i++) p[i] = c; }
}
// filled rounded box with an optional border of width bw
static void box(int x, int y, int w, int h, float r, col_t fill, col_t line, float bw) {
  y += offY;
  if (offBand(y, y + h)) return;
  int y0 = clampi(y, bandY, bandY + BAND_H), y1 = clampi(y + h, bandY, bandY + BAND_H);
  int ir = (int)ceilf(r) + 1;
  for (int j = y0; j < y1; j++) {
    bool cornerRow = (j < y + ir) || (j >= y + h - ir);
    float ey = (float)((j - y < y + h - 1 - j) ? j - y : y + h - 1 - j) + 0.5f;    // distance to top/bottom edge
    for (int i = x; i < x + w; i++) {
      bool cornerCol = (i < x + ir) || (i >= x + w - ir);
      if (!cornerRow && !cornerCol) {            // plain middle: fill quickly
        int e = x + w - ir;
        if (e > i) { for (; i < e; i++) px(i, j, fill, 255); i--; continue; }
      }
      float ex = (float)((i - x < x + w - 1 - i) ? i - x : x + w - 1 - i) + 0.5f;
      float d;
      if (ex < r && ey < r) { float a = r - ex, b = r - ey; d = r - sqrtf(a * a + b * b); }
      else d = ex < ey ? ex : ey;
      int a = cov(d + 0.5f);
      if (a <= 0) continue;
      col_t c = bw > 0 ? mix(line, fill, cov(d - bw + 0.5f)) : fill;
      px(i, j, c, a);
    }
  }
}
static void disc(float cx, float cy, float r, col_t c, int alpha = 255) {
  cy += offY;
  if (offBand((int)(cy - r - 1), (int)(cy + r + 1))) return;
  for (int j = (int)(cy - r - 1); j <= (int)(cy + r + 1); j++)
    for (int i = (int)(cx - r - 1); i <= (int)(cx + r + 1); i++) {
      float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
      px(i, j, c, cov(r - sqrtf(dx * dx + dy * dy) + 0.5f) * alpha / 255);
    }
}
static void ring(float cx, float cy, float r, float wd, col_t c) {
  cy += offY; const float e = r + wd * 0.5f + 1.5f;
  if (offBand((int)(cy - e), (int)(cy + e))) return;
  for (int j = (int)(cy - e); j <= (int)(cy + e); j++)
    for (int i = (int)(cx - e); i <= (int)(cx + e); i++) {
      float dx = i + 0.5f - cx, dy = j + 0.5f - cy;
      px(i, j, c, cov(wd * 0.5f - fabsf(sqrtf(dx * dx + dy * dy) - r) + 0.5f));
    }
}
static void line(float x0, float y0, float x1, float y1, float wd, col_t c, int alpha = 255) {
  y0 += offY; y1 += offY;
  float hw = wd * 0.5f;
  int ya = (int)floorf((y0 < y1 ? y0 : y1) - hw - 1), yb = (int)ceilf((y0 > y1 ? y0 : y1) + hw + 1);
  if (offBand(ya, yb)) return;
  int xa = (int)floorf((x0 < x1 ? x0 : x1) - hw - 1), xb = (int)ceilf((x0 > x1 ? x0 : x1) + hw + 1);
  if (ya < bandY) ya = bandY;
  if (yb > bandY + BAND_H - 1) yb = bandY + BAND_H - 1;
  float dx = x1 - x0, dy = y1 - y0, L = dx * dx + dy * dy;
  for (int j = ya; j <= yb; j++) for (int i = xa; i <= xb; i++) {
    float ax = i + 0.5f - x0, ay = j + 0.5f - y0;
    float t = L > 0 ? clampf((ax * dx + ay * dy) / L, 0, 1) : 0;
    float ex = ax - t * dx, ey = ay - t * dy;
    float d = hw + 0.5f - sqrtf(ex * ex + ey * ey);
    if (d > 0) px(i, j, c, cov(d) * alpha / 255);
  }
}
// 270-degree gauge, open at the bottom
static void gauge(float cx, float cy, float r, float wd, float pct, col_t fg, bool on) {
  float cyo = cy + offY;
  if (offBand((int)(cyo - r - wd), (int)(cyo + r + wd))) return;
  float sweep = clampf(pct, 0, 100) * 2.7f * 0.0174533f;
  for (int j = (int)(cyo - r - wd); j <= (int)(cyo + r + wd); j++) {
    if (j < bandY || j >= bandY + BAND_H) continue;
    for (int i = (int)(cx - r - wd); i <= (int)(cx + r + wd); i++) {
      float dx = i + 0.5f - cx, dy = j + 0.5f - cyo, q = sqrtf(dx * dx + dy * dy);
      int a = cov(wd * 0.5f - fabsf(q - r) + 0.5f);
      if (a <= 0) continue;
      float an = atan2f(dy, dx) - 2.35619f;                 // 0 = lower left
      while (an < 0) an += 6.28319f;
      if (an > 4.71239f) {                                  // the open part, softened at both ends
        float e = (an < 5.4978f) ? (an - 4.71239f) * q : (6.28319f - an) * q;
        a = a * cov(1.0f - e) / 255;
        if (a <= 0) continue;
        an = (an < 5.4978f) ? 4.71239f : 0;
      }
      col_t c = on ? mix(cDIM, fg, cov((sweep - an) * q + 0.5f)) : cDIM;
      px(i, j, c, a);
    }
  }
}
static void bar(int x, int y, int w, int h, float p, col_t c) {
  box(x, y, w, h, h * 0.5f, cDIM, 0, 0);
  int f = (int)(w * clampf(p, 0, 100) / 100.f + 0.5f);
  if (f > 0) box(x, y, f < h ? h : f, h, h * 0.5f, c, 0, 0);
}
static void tri(float ax, float ay, float bx, float by, float cx, float cy, col_t c) {
  ay += offY; by += offY; cy += offY;
  int y0 = (int)fminf(ay, fminf(by, cy)), y1 = (int)ceilf(fmaxf(ay, fmaxf(by, cy)));
  if (offBand(y0, y1)) return;
  int x0 = (int)fminf(ax, fminf(bx, cx)), x1 = (int)ceilf(fmaxf(ax, fmaxf(bx, cx)));
  float s = ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax)) < 0 ? -1.f : 1.f;
  for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
    float X = i + .5f, Y = j + .5f;
    if (s * ((bx - ax) * (Y - ay) - (by - ay) * (X - ax)) >= 0 && s * ((cx - bx) * (Y - by) - (cy - by) * (X - bx)) >= 0 &&
        s * ((ax - cx) * (Y - cy) - (ay - cy) * (X - cx)) >= 0) px(i, j, c, 255);
  }
}

// ---------------------------------------------------------------- text
static uint16_t nextCp(const char*& s) {       // small UTF-8 reader; accents fall back to plain letters
  uint8_t a = (uint8_t)*s++;
  if (a < 0x80) return a;
  uint32_t cp = 0; int n = a >= 0xF0 ? 3 : a >= 0xE0 ? 2 : 1;
  cp = a & (0x3F >> n);
  while (n-- > 0 && ((uint8_t)*s & 0xC0) == 0x80) cp = (cp << 6) | ((uint8_t)*s++ & 0x3F);
  if (cp == 0xB0 || cp == 0xB7) return (uint16_t)cp;
  if (cp >= 0xC0 && cp <= 0xFF) return (uint16_t)"AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy"[cp - 0xC0];
  if (cp == 0x100 || cp == 0x102) return 'A';
  if (cp == 0x101 || cp == 0x103) return 'a';
  if (cp == 0x2013 || cp == 0x2014) return '-';
  if (cp == 0x2019) return '\'';
  return '?';
}
static const Glyph* glyph(const Font& f, uint16_t cp) {
  if (f.n > 90) { if (cp >= 32 && cp < 127) return &f.g[cp - 32]; if (cp == 0xB0) return &f.g[95]; if (cp == 0xB7) return &f.g[96]; return &f.g['?' - 32]; }
  for (int i = 0; i < f.n; i++) if (f.g[i].cp == cp) return &f.g[i];
  return &f.g[0];
}
static int textW(const char* s, const Font& f) { int w = 0; while (*s) w += glyph(f, nextCp(s))->adv; return w; }
enum { L_, M_, R_ };
// y is the vertical middle of the text
static void txt(int x, int y, const char* s, const Font& f, col_t c, int al = L_) {
  y += offY;
  int base = y + (f.cap + 1) / 2;
  if (offBand(base - f.cap - 4, base + f.cap / 2 + 2)) return;
  if (al) { int w = textW(s, f); x -= al == M_ ? w / 2 : w; }
  while (*s) {
    const Glyph* g = glyph(f, nextCp(s));
    const uint8_t* b = f.bits + g->off; int k = 0;
    for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++, k++) {
      int v = (k & 1) ? (b[k >> 1] & 15) : (b[k >> 1] >> 4);
      if (v) px(x + g->x + i, base + g->y + j, c, v * 17);
    }
    x += g->adv;
  }
}
static void txtFit(int x, int y, const char* s, const Font& f, col_t c, int maxW, int al = L_) {
  if (textW(s, f) <= maxW) { txt(x, y, s, f, c, al); return; }
  char b[64]; int n = (int)strlen(s); if (n > 60) n = 60;
  for (; n > 0; n--) {
    if (((uint8_t)s[n] & 0xC0) == 0x80) continue;         // never cut inside a letter
    memcpy(b, s, n); strcpy(b + n, ".."); if (textW(b, f) <= maxW) break;
  }
  txt(x, y, b, f, c, al);
}

// ---------------------------------------------------------------- QR code (versions 1-5, level L)
static uint8_t qrM[37 * 37]; static int qrN = 0; static char qrDone[96] = "\x01";
static uint8_t gfMul(uint8_t x, uint8_t y) { int z = 0; for (int i = 7; i >= 0; i--) { z = (z << 1) ^ ((z >> 7) * 0x11D); if ((y >> i) & 1) z ^= x; } return (uint8_t)z; }
static bool qrMaskBit(int m, int r, int c) {
  switch (m) { case 0: return (r + c) % 2 == 0; case 1: return r % 2 == 0; case 2: return c % 3 == 0; case 3: return (r + c) % 3 == 0;
    case 4: return (r / 2 + c / 3) % 2 == 0; case 5: return (r * c) % 2 + (r * c) % 3 == 0; case 6: return ((r * c) % 2 + (r * c) % 3) % 2 == 0; default: return ((r * c) % 3 + (r + c) % 2) % 2 == 0; }
}
static void qrSet(int r, int c, int v) { if (r >= 0 && c >= 0 && r < qrN && c < qrN) qrM[r * qrN + c] = (uint8_t)(v ? 3 : 2); }  // bit1 = reserved
static bool qrBuild(const char* s, int mask) {
  static const uint8_t DC[6] = { 0, 19, 34, 55, 80, 108 }, EC[6] = { 0, 7, 10, 15, 20, 26 };
  int len = (int)strlen(s), v = 0;
  for (int i = 1; i <= 5; i++) if (len + 2 <= DC[i]) { v = i; break; }
  if (!v) return false;
  qrN = 17 + 4 * v; memset(qrM, 0, sizeof(qrM));
  uint8_t cw[134]; memset(cw, 0, sizeof(cw));
  int bit = 0;
  auto put = [&](int val, int n) { for (int i = n - 1; i >= 0; i--, bit++) if ((val >> i) & 1) cw[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7)); };
  put(4, 4); put(len, 8); for (int i = 0; i < len; i++) put((uint8_t)s[i], 8);
  bit = len + 2;                                          // terminator and padding are already zero bits
  for (int i = bit, k = 0; i < DC[v]; i++, k++) cw[i] = (k & 1) ? 0x11 : 0xEC;
  int ec = EC[v]; uint8_t gen[26]; memset(gen, 0, sizeof(gen)); gen[ec - 1] = 1; uint8_t root = 1;
  for (int i = 0; i < ec; i++) { for (int j = 0; j < ec; j++) { gen[j] = gfMul(gen[j], root); if (j + 1 < ec) gen[j] ^= gen[j + 1]; } root = gfMul(root, 2); }
  uint8_t rem[26]; memset(rem, 0, sizeof(rem));
  for (int i = 0; i < DC[v]; i++) { uint8_t f = cw[i] ^ rem[0]; memmove(rem, rem + 1, ec - 1); rem[ec - 1] = 0; for (int j = 0; j < ec; j++) rem[j] ^= gfMul(gen[j], f); }
  memcpy(cw + DC[v], rem, ec);
  for (int k = 0; k < 3; k++) {                           // finder patterns
    int r0 = k == 2 ? qrN - 7 : 0, c0 = k == 1 ? qrN - 7 : 0;
    for (int r = -1; r <= 7; r++) for (int c = -1; c <= 7; c++) {
      bool in = r >= 0 && r <= 6 && c >= 0 && c <= 6;
      qrSet(r0 + r, c0 + c, in && (r == 0 || r == 6 || c == 0 || c == 6 || (r >= 2 && r <= 4 && c >= 2 && c <= 4)));
    }
  }
  if (v > 1) { int p = qrN - 7; for (int r = -2; r <= 2; r++) for (int c = -2; c <= 2; c++) qrSet(p + r, p + c, abs(r) == 2 || abs(c) == 2 || (!r && !c)); }
  for (int i = 8; i < qrN - 8; i++) { qrSet(6, i, i % 2 == 0); qrSet(i, 6, i % 2 == 0); }
  int d = (1 << 3) | mask, f = d; for (int i = 0; i < 10; i++) f = (f << 1) ^ ((f >> 9) * 0x537);
  int fm = ((d << 10) | f) ^ 0x5412;
  for (int i = 0; i < 15; i++) {
    int b = (fm >> i) & 1;
    if (i < 6) qrSet(i, 8, b); else if (i < 8) qrSet(i + 1, 8, b); else qrSet(qrN - 15 + i, 8, b);
    if (i < 8) qrSet(8, qrN - 1 - i, b); else if (i < 9) qrSet(8, 7, b); else qrSet(8, 14 - i, b);
  }
  qrSet(qrN - 8, 8, 1);
  int i = 0, total = (DC[v] + ec) * 8;
  for (int right = qrN - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < qrN; vert++) for (int j = 0; j < 2; j++) {
      int c = right - j; bool up = ((right + 1) & 2) == 0; int r = up ? qrN - 1 - vert : vert;
      if (qrM[r * qrN + c] & 2) continue;
      int b = i < total ? (cw[i >> 3] >> (7 - (i & 7))) & 1 : 0; i++;
      qrM[r * qrN + c] = (uint8_t)(b ^ (qrMaskBit(mask, r, c) ? 1 : 0));
    }
  }
  for (int k = 0; k < qrN * qrN; k++) qrM[k] &= 1;
  return true;
}
static void drawQR(int cx, int y, const char* s) {
  if (strcmp(qrDone, s)) { qrN = 0; if (*s) qrBuild(s, 2); strncpy(qrDone, s, sizeof(qrDone) - 1); }
  if (!qrN) return;
  int m = 4, w = (qrN + 6) * m, x = cx - w / 2;
  rect(x, y, w, w, 0xFFFF);
  for (int r = 0; r < qrN; r++) for (int c = 0; c < qrN; c++) if (qrM[r * qrN + c]) rect(x + (c + 3) * m, y + (r + 3) * m, m, m, 0);
}

// ---------------------------------------------------------------- navigation
enum Page { P_HOME, P_SENSORS, P_CPU, P_GPU, P_RAM, P_DESK, P_WEATHER, P_SETTINGS, P_WIFI, P_WIFI_ADD, P_WIFI_SAVED, P_BRIGHT, P_AUTO, P_NIGHT,
            P_THEME, P_LOC, P_LOC_SAVED, P_LOC_ADD, P_LOC_GUESS, P_MAINT, P_CALIB, P_PAIR, P_UPDATE };
enum Act { A_NONE, A_GO, A_BACK, A_TAB, A_PEAK, A_MAINT, A_TOGGLE, A_STEP, A_THEME, A_NET, A_NETDEL, A_PLACE, A_PLACEDEL, A_DETECT, A_GUESS_OK, A_RESTART, A_RESET, A_SWALLOW, A_UPCHECK, A_UPGO };
struct Zone { int16_t x, y, w, h; uint8_t act; int16_t arg; };
static Zone zones[24]; static int zoneN = 0;
static Page page = P_DESK, pageBefore = P_DESK;
static uint32_t now_ = 0, enterAt = 0, lastTouch = 0, wakeUntil = 0;
static bool pcOld = false;                // the PC is there, but its latest reading is late
static bool dirty = true, pcOn = false, lossDone = true, pageChanged = false;
static int graphTab = 0, askDelete = -1; static bool askReset = false;
static int pressAct = 0, pressArg = 0; static bool pressing = false;
static float aCu = 0, aGu = 0, aRu = 0;                         // animated meters
static float aPw = -1;                                          // whole-PC power estimate in watts, -1 = not known
static float homeP = 1;                                         // Home layout: 0 = PC on, 1 = PC off, between = changing
static bool uiFade = false;                                     // true while a new page is fading in
static int pkCt = NA, pkCp = NA, pkGt = NA, pkGp = NA;          // peaks
static int16_t hist[6][HIST_N]; static int histN = 0; static uint32_t histAt = 0;   // cpu t,p,l  gpu t,p,l
struct Pulse { uint32_t t[PULSE_N]; int16_t v[PULSE_N]; int n; };
static Pulse puC, puG;
static int calStep = 0; static float calRaw[2][2];

static void go(Page p) {
  if (p == page) return;
  if (page == P_WIFI_ADD) hookWifiPortal(false);
  if (page == P_LOC_ADD) hookCityPortal(false);
  if (page == P_PAIR && pairCode[0]) hookPairCancel();
  if (p == P_PAIR) pageBefore = page;
  page = p; enterAt = now_; lastTouch = now_; dirty = true; pageChanged = true; graphTab = 0; askDelete = -1; askReset = false;
  if (p == P_HOME || p == P_SENSORS || p == P_CPU || p == P_GPU) { aCu = aGu = aRu = 0; }
  if (p == P_WIFI_ADD) { joinState = 0; hookWifiPortal(true); }
  if (p == P_LOC_ADD) hookCityPortal(true);
  if (p == P_CALIB) calStep = 0;
}
static Page parentOf(Page p) {
  switch (p) {
    case P_CPU: case P_GPU: case P_RAM: return P_SENSORS;
    case P_WEATHER: return P_DESK;
    case P_WIFI: case P_BRIGHT: case P_AUTO: case P_NIGHT: case P_THEME: case P_LOC: case P_MAINT: case P_UPDATE: return P_SETTINGS;
    case P_WIFI_ADD: case P_WIFI_SAVED: return P_WIFI;
    case P_LOC_SAVED: case P_LOC_ADD: case P_LOC_GUESS: return P_LOC;
    case P_CALIB: return P_MAINT;
    case P_PAIR: return pageBefore;
    default: return P_HOME;
  }
}
static bool hot(int act, int arg) { return pressing && pressAct == act && pressArg == arg; }
static void zone(int x, int y, int w, int h, int act, int arg = 0) {
  if (zoneN < 24) { Zone z = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)act, (int16_t)arg }; zones[zoneN++] = z; }
}
static bool inNightHours() {
  if (!cfg.nightOn || !clk.ok || cfg.nightStart == cfg.nightEnd) return false;
  if (cfg.nightStart < cfg.nightEnd) return clk.h >= cfg.nightStart && clk.h < cfg.nightEnd;
  return clk.h >= cfg.nightStart || clk.h < cfg.nightEnd;
}
static bool nightView() { return page == P_DESK && inNightHours() && (int32_t)(now_ - wakeUntil) >= 0; }
static int uiBrightness() {                                     // percent
  if (!cfg.autoBright) return cfg.dayLevel;
  if (!inNightHours()) return cfg.dayLevel;
  if (page == P_DESK && !nightView()) return cfg.nightLevel < 30 ? 30 : cfg.nightLevel;   // woken by a tap
  if (page == P_BRIGHT) return cfg.dayLevel;
  return cfg.nightLevel;
}

// ---------------------------------------------------------------- widgets
static col_t useCol(int p) { return p < 50 ? th->cool : p < 75 ? cYEL : cRED; }
static col_t tmpCol(int t) { return t < 60 ? cGRN : t < 80 ? cYEL : cRED; }
static col_t wxCol(int t) { return t < 15 ? th->cool : t < 30 ? cGRN : cORG; }
static void card(int y, int h, int x = 4, int w = 232, bool on = true, bool lit = false) {
  box(x, y, w, h, 9, lit ? th->btn : th->card, on ? th->line : cOFF, lit ? 2.4f : 1.5f);
}
static void chev(int x, int y, col_t c, bool left = false) {
  int q = left ? -1 : 1; line(x - 2 * q, y - 5, x + 3 * q, y, 2, c); line(x + 3 * q, y, x - 2 * q, y + 5, 2, c);
}
static void wifiIcon(int x, int y, col_t c, int rssi = -40) {
  int bars = rssi > -60 ? 3 : rssi > -72 ? 2 : 1;
  disc(x, y, 1.8f, c);
  for (int k = 1; k <= 3; k++) {
    col_t cc = k <= bars ? c : cDIM; float r = 4.f * k, ox = 0, oy = 0;
    for (int a = 0; a <= 6; a++) { float t = (225 + a * 15) * 0.0174533f, X = x + r * cosf(t), Y = y + r * sinf(t); if (a) line(ox, oy, X, Y, 1.9f, cc); ox = X; oy = Y; }
  }
}
static void clockText(char* b, int h, int m, bool ap) { int q = h % 12; if (!q) q = 12; snprintf(b, 12, ap ? "%d:%02d %s" : "%d:%02d", q, m, h < 12 ? "AM" : "PM"); }
static void hourText(char* b, int h) { int q = h % 12; if (!q) q = 12; snprintf(b, 8, "%d %s", q, h < 12 ? "AM" : "PM"); }
static void topBar(bool homeBtn, int clkA = 255) {
  char b[24]; if (clk.ok) clockText(b, clk.h, clk.m, true); else strcpy(b, "--:--");
  if (clkA > 0) txt(6, 15, b, F12, mix(cBLK, cfg.theme == 0 ? cORG : th->title, clkA));
  if (homeBtn) { box(88, 3, 63, 24, 7, hot(A_GO, P_HOME) ? th->line : C565(30,38,46), th->line, 1.2f); txt(119, 15, "HOME", F11, cWHT, M_); zone(70, 0, 100, 32, A_GO, P_HOME); }
  txt(191, 15, "PC", F11, pcOn ? cWHT : cGRY, R_);
  if (pcOn) disc(200, 15, 4, pcOld || now_ - pcLast > 3000 ? cORG : cGRN);      // amber: showing the last values else ring(200, 15, 3.6f, 1.4f, cGRY);
  wifiIcon(223, 20, wifiUp ? cGRN : cOFF, wifiUp ? wifiRssi : -40);
}
static void navBar(const char* title, const char* next, int nextPage, const char* back = "BACK") {
  bool h = hot(A_BACK, 0); chev(10, 15, h ? cWHT : th->line, true); txt(17, 15, back, F11, h ? th->line : cWHT); zone(0, 0, 76, 34, A_BACK);
  txt(122, 15, title, F13, th->title, M_);
  if (next) { bool n = hot(A_GO, nextPage); txt(222, 15, next, F11, n ? th->line : cWHT, R_); chev(230, 15, th->line); zone(164, 0, 76, 34, A_GO, nextPage); }
  rect(0, 30, 240, 1, cDIM);
}
static void button(int x, int y, int w, int h, const char* s, const Font& f, int act, int arg = 0, col_t edge = 0) {
  bool p = hot(act, arg); box(x, y, w, h, 7, p ? th->line : th->btn, edge ? edge : th->line, 1.5f); txt(x + w / 2, y + h / 2, s, f, cWHT, M_); zone(x - 3, y - 3, w + 6, h + 6, act, arg);
}
static void toggleRow(const char* s, bool on, int arg) {
  card(38, 50, 4, 232, true, hot(A_TOGGLE, arg)); txt(14, 63, s, F14, cWHT);
  box(184, 52, 44, 22, 11, on ? C565(20,150,80) : cDIM, 0, 0); disc(on ? 217 : 195, 63, 9, cWHT); zone(4, 36, 232, 54, A_TOGGLE, arg);
}
static void stepper(int y, const char* s, const char* v, int id) {
  txt(14, y + 16, s, F13, cWHT); button(88, y, 38, 32, "-", F16, A_STEP, id * 2); txt(161, y + 16, v, F14, th->cool, M_); button(196, y, 38, 32, "+", F16, A_STEP, id * 2 + 1);
}
static void updateIcon(int x, int y, col_t c) { line(x, y - 11, x, y + 3, 2.6f, c); line(x - 6, y - 3, x, y + 3, 2.6f, c); line(x + 6, y - 3, x, y + 3, 2.6f, c); line(x - 10, y + 10, x + 10, y + 10, 2.6f, c); }
static void sun(int x, int y, float r) { disc(x, y, r, cYEL); for (int a = 0; a < 8; a++) { float t = a * 0.785398f, c = cosf(t), s = sinf(t); line(x + c * r * 1.45f, y + s * r * 1.45f, x + c * r * 1.9f, y + s * r * 1.9f, 1.8f, cYEL); } }
static void moonIcon(int x, int y, float r, col_t c, col_t bg) { disc(x, y, r, c); disc(x + r * .55f, y - r * .3f, r * .9f, bg); }
static void cloud(int x, int y, col_t c) { disc(x - 7, y + 1, 6, c); disc(x, y - 4, 8, c); disc(x + 8, y + 1, 6, c); box(x - 13, y, 27, 7, 3, c, 0, 0); }
static void gear(int x, int y, float r, col_t c) { for (int a = 0; a < 8; a++) { float t = a * 0.785398f; line(x, y, x + cosf(t) * r * 1.25f, y + sinf(t) * r * 1.25f, r * .5f, c); } disc(x, y, r, c); disc(x, y, r * .42f, th->card); }
static const char* wxWord(int c) {
  if (c <= 1) return "Clear"; if (c == 2) return "Partly cloudy"; if (c == 3) return "Cloudy"; if (c <= 48) return "Fog"; if (c <= 57) return "Drizzle";
  if (c <= 67) return "Rain"; if (c <= 77) return "Snow"; if (c <= 82) return "Showers"; if (c <= 86) return "Snow"; return "Storm";
}
static void wxIcon(int x, int y, int c, bool day, bool small) {
  const col_t cl = C565(190,204,216); float r = small ? 6 : 9;
  if (c <= 1) { if (day) sun(x, y, r); else moonIcon(x, y, r + 2, C565(200,210,225), th->card); return; }
  if (c == 2) { if (day) sun(x + 6, y - 5, 5); else moonIcon(x + 7, y - 6, 6, C565(200,210,225), th->card); cloud(x - 2, y + 2, cl); return; }
  if (c == 3) { cloud(x, y, cl); return; }
  if (c <= 48) { for (int i = 0; i < 4; i++) line(x - 11 + (i & 1) * 3, y - 8 + i * 5, x + 9 + (i & 1) * 3, y - 8 + i * 5, 2, cl); return; }
  cloud(x, y - 3, cl);
  bool snow = (c >= 71 && c <= 77) || c == 85 || c == 86;
  if (c >= 95) { line(x + 2, y + 5, x - 3, y + 10, 2, cYEL); line(x - 3, y + 10, x + 3, y + 10, 2, cYEL); line(x + 3, y + 10, x - 1, y + 15, 2, cYEL); }
  else for (int i = -1; i <= 1; i++) { if (snow) disc(x + i * 7, y + 10, 1.8f, cWHT); else line(x + i * 7 + 1, y + 7, x + i * 7 - 1, y + 12, 1.8f, C565(80,170,255)); }
}
static void pctText(char* b, float v, bool on) { if (on) snprintf(b, 8, "%d%%", (int)(v + .5f)); else strcpy(b, "--"); }
static void meter(int cx, int cy, float shown, int real, const Font& f) {
  bool on = pcOn && real != NA; col_t c = on ? useCol((int)shown) : cGRY; char b[8]; gauge(cx, cy, 24, 6, shown, c, on); pctText(b, shown, on); txt(cx, cy, b, f, c, M_);
}
static void ghz(char* b, int mhz) { if (mhz >= 1000) snprintf(b, 16, "%d.%d GHz", mhz / 1000, (mhz % 1000) / 100); else snprintf(b, 16, "%d MHz", mhz); }
static void gb(char* b, int mb) { snprintf(b, 12, "%d.%d", mb / 1024, (mb % 1024) * 10 / 1024); }
static void fanText(char* b, int rpm, bool gpu, col_t& c) { c = th->soft; if (rpm == 0 && gpu) strcpy(b, "Fan idle"); else { snprintf(b, 20, "Fan %d RPM", rpm); if (rpm == 0) c = cRED; } }

static void pulseAdd(Pulse& p, int v) {
  if (v == NA) return;
  if (p.n == PULSE_N) { memmove(p.t, p.t + 1, sizeof(p.t) - sizeof(p.t[0])); memmove(p.v, p.v + 1, sizeof(p.v) - sizeof(p.v[0])); p.n--; }
  p.t[p.n] = now_; p.v[p.n++] = (int16_t)v;
}
// The pulse: real power readings, gliding about 11 seconds across the card.
static void pulse(int x, int y, int w, int h, const Pulse& p, int peak, col_t c, int load) {
  rect(x, y + h, w, 1, cDIM);
  if (!pcOn || p.n < 2) { line(x, y + h - 3, x + w - 1, y + h - 3, 1.4f, cGRY); return; }
  const float span = 11000.f; const uint32_t T = now_ - 1200;     // small delay so the line always has a next point
  float xe = x + w - 5, pxms = (w - 5) / span; if (peak < 20) peak = 20;
  float lo = 1e9f, hi = 0;                                        // fit the visible part, but keep small idle wobbles small
  for (int i = 0; i < p.n; i++) if ((int32_t)(T - p.t[i]) < (int32_t)span) { if (p.v[i] < lo) lo = p.v[i]; if (p.v[i] > hi) hi = p.v[i]; }
  if (lo > hi) lo = 0;
  lo *= 0.8f; if (hi < lo + peak * 0.4f) hi = lo + peak * 0.4f;
  #define PY(v) (y + h - 3 - clampf(((float)(v) - lo) / (hi - lo), 0, 1) * (h - 7))
  float ox = 0, oy = 0, hx = xe, hy = y + h - 3; bool have = false;
  for (int i = 0; i < p.n; i++) {
    int32_t d = (int32_t)(T - p.t[i]); float X = xe - d * pxms, Y = PY(p.v[i]); bool last = false;
    if (d < 0) { if (!have) { hy = Y; break; } float k = (xe - ox) / (X - ox); Y = oy + (Y - oy) * k; X = xe; last = true; }
    if (have && X > x) {
      float sx = ox, sy = oy; if (sx < x) { sy = oy + (Y - oy) * (x - ox) / (X - ox); sx = x; }
      line(sx, sy, X, Y, 5, c, 70); line(sx, sy, X, Y, 1.7f, c);
    }
    ox = X; oy = Y; have = true; hx = X; hy = Y; if (last) break;
  }
  float beat = 0.5f + 0.5f * sinf(now_ * 0.00628f * (0.8f + clampi(load, 0, 100) * 0.018f));   // beats faster under load
  disc(hx, hy, 3.f + beat * 2.f, c, 120); disc(hx, hy, 2, cWHT);
  #undef PY
}

// ---------------------------------------------------------------- screens
static float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static void dimRows(int y0, int y1, int a) {                    // fade rows already drawn; a = 0 black .. 255 unchanged
  if (a >= 255) return;
  int j0 = clampi(y0, bandY, bandY + BAND_H), j1 = clampi(y1, bandY, bandY + BAND_H);
  for (int j = j0; j < j1; j++) { uint16_t* p = band + (j - bandY) * SCR_W; for (int i = 0; i < SCR_W; i++) if (p[i]) p[i] = mix(cBLK, p[i], a); }
}

// PC on: Sensors above Desk Mode. PC off: Desk Mode grows over the Sensors area.
// homeP runs 0..1 in three steps: Sensors fades, the Desk Mode edge glides, the big clock fades in.
static void scrHome() {
  static const char* WD[7] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
  static const char* MO[12] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
  char b[48]; int sA = (int)(255 * ease(1 - homeP / .22f)), cA = (int)(255 * ease((homeP - .78f) / .22f));
  int top = 168 - (int)(134 * ease((homeP - .2f) / .6f) + .5f);
  topBar(false, 255 - cA);
  if (sA > 0) {
    card(34, 130, 4, 232, pcOn, hot(A_GO, P_SENSORS));
    txt(14, 48, "SENSORS", F13, pcOn ? th->title : cGRY); chev(224, 48, pcOn ? th->line : cGRY);
    meter(66, 88, aCu, pc.cu, F14); meter(174, 88, aGu, pc.gu, F14);
    txt(38, 122, "CPU", F11, cWHT); txt(145, 122, "GPU", F11, cWHT);
    if (pcOn) {
      if (pc.ct != NA) { snprintf(b, 12, "%d\xC2\xB0", pc.ct); txt(95, 122, b, F13, tmpCol(pc.ct), R_); }
      if (pc.gt != NA) { snprintf(b, 12, "%d\xC2\xB0", pc.gt); txt(203, 122, b, F13, tmpCol(pc.gt), R_); }
      bool g = pc.gp != NA; int w = g ? pc.gp : pc.cp;             // no GPU power? show CPU power
      pulse(14, 131, 168, 27, g ? puG : puC, g ? pc.gpk : pc.cpk, th->p2, g ? pc.gu : pc.cu);
      if (w != NA) { snprintf(b, 12, "%d W", w); txt(227, 147, b, F12, th->p2, R_); }
    }
    dimRows(32, 167, sA);
  }
  if (pcOn) { zone(4, 34, 232, 130, A_GO, P_SENSORS); zone(4, 168, 232, 100, A_GO, P_DESK); } else zone(4, 34, 232, 234, A_GO, P_DESK);
  bool lit = hot(A_GO, P_DESK); col_t bg = lit ? th->btn : th->card;
  card(top, 268 - top, 4, 232, true, lit); txt(14, top + 14, "DESK MODE", F13, th->title); chev(224, top + 14, th->line);
  if (cA > 0) {
    if (clk.ok) { clockText(b, clk.h, clk.m, false); int w = textW(b, F58), x = 120 - (w + 34) / 2; txt(x, 93, b, F58, mix(bg, cWHT, cA)); txt(x + w + 8, 107, clk.h < 12 ? "AM" : "PM", F20, mix(bg, th->cool, cA)); }
    else txt(120, 93, "--:--", F58, mix(bg, cGRY, cA), M_);
    if (wx.ok && wx.days) for (int i = 0; i < wx.days; i++) { int x = 46 + i * 74; snprintf(b, 8, "%.3s", WD[wx.dDay[i] % 7]); txt(x, 140, b, F11, mix(bg, cGRY, cA), M_); snprintf(b, 24, "%d\xC2\xB0 / %d\xC2\xB0", wx.dMax[i], wx.dMin[i]); txt(x, 158, b, F13, mix(bg, cWHT, cA), M_); }
    else txt(120, 150, !cfg.places ? "Set your city for a forecast" : wifiUp ? "Loading the forecast.." : "No Wi-Fi", F12, mix(bg, cGRY, cA), M_);
    rect(14, 180, 212, 1, mix(bg, cGRY, cA * 2 / 3));
  }
  if (clk.ok) { txt(14, 203, WD[clk.wday], F16, cWHT); snprintf(b, 32, "%d %s %d", clk.mday, MO[clk.mon], clk.year); txt(14, 224, b, F12, th->soft); }
  else txt(14, 206, "Setting the clock..", F12, cGRY);
  txtFit(14, 249, cfg.places ? cfg.pl[cfg.place].name : "Set your city", F12, th->soft, 104);
  if (wx.ok) { wxIcon(146, 214, wx.code, wx.day, false); snprintf(b, 12, "%d\xC2\xB0", wx.temp); txt(225, 213, b, F28, wxCol(wx.temp), R_); txt(224, 242, wxWord(wx.code), F12, cWHT, R_); }
  card(272, 44, 4, 232, true, hot(A_GO, P_SETTINGS)); zone(4, 270, 232, 50, A_GO, P_SETTINGS); gear(76, 294, 8, th->line); txt(94, 294, "SETTINGS", F14, cWHT); if (upState == U_READY) disc(222, 294, 5, cGRN);
}
static void scrSensors() {
  char b[48], g[24]; col_t c; topBar(true);
  int y = 34; card(y, 98, 4, 232, true, hot(A_GO, P_CPU)); zone(4, y, 232, 98, A_GO, P_CPU);
  txtFit(12, y + 13, pc.cpu[0] ? pc.cpu : "Processor", F11, th->title, 204); chev(226, y + 13, th->line);
  meter(40, y + 54, aCu, pc.cu, F14); txt(40, y + 87, "LOAD", F10, cGRY, M_);
  if (pcOn && pc.ct != NA) { snprintf(b, 12, "%d\xC2\xB0""C", pc.ct); txt(78, y + 35, b, F20, tmpCol(pc.ct)); } else txt(78, y + 35, "--\xC2\xB0""C", F20, cGRY);
  if (pcOn && pc.cc != NA) { ghz(b, pc.cc); txt(228, y + 35, b, F13, cWHT, R_); }
  bool fan = pcOn && pc.cf != NA; if (fan) { fanText(b, pc.cf, false, c); txt(78, y + 54, b, F11, c); }
  int py = fan ? y + 63 : y + 52; pulse(78, py, 102, y + 92 - py, puC, pc.cpk, th->p1, pc.cu);
  if (pcOn && pc.cp != NA) { snprintf(b, 12, "%d W", pc.cp); txt(228, y + 80, b, F13, th->p1, R_); }
  y = 136; card(y, 104, 4, 232, true, hot(A_GO, P_GPU)); zone(4, y, 232, 104, A_GO, P_GPU);
  txtFit(12, y + 13, pc.gpu[0] ? pc.gpu : "Graphics", F11, th->title, 204); chev(226, y + 13, th->line);
  meter(40, y + 55, aGu, pc.gu, F14); txt(40, y + 89, "LOAD", F10, cGRY, M_);
  if (pcOn && pc.gt != NA) { snprintf(b, 12, "%d\xC2\xB0""C", pc.gt); txt(78, y + 33, b, F20, tmpCol(pc.gt)); } else txt(78, y + 33, "--\xC2\xB0""C", F20, cGRY);
  if (pcOn && pc.gc != NA) { ghz(b, pc.gc); txt(228, y + 33, b, F13, cWHT, R_); }
  int ly = y + 51;
  if (pcOn && pc.gf != NA) { fanText(b, pc.gf, true, c); txt(78, ly, b, F11, c); ly += 14; }
  if (pcOn && pc.vu != NA && pc.vt > 0) { gb(g, pc.vu); snprintf(b, 40, "VRAM %s/%d GB", g, (pc.vt + 512) / 1024); txt(78, ly, b, F11, th->soft); int p = (int)((int64_t)pc.vu * 100 / pc.vt); snprintf(b, 8, "%d%%", p); txt(228, ly, b, F11, useCol(p), R_); ly += 14; }
  pulse(78, ly - 6, 102, y + 99 - (ly - 6), puG, pc.gpk, th->p2, pc.gu);
  if (pcOn && pc.gp != NA) { snprintf(b, 12, "%d W", pc.gp); txt(228, y + 88, b, F13, th->p2, R_); }
  y = 244; card(y, 72, 4, 114, true, hot(A_GO, P_RAM)); zone(4, y, 114, 76, A_GO, P_RAM);              // left half: memory
  txt(12, y + 12, "RAM", F11, th->title); chev(108, y + 12, th->line);
  bool r = pcOn && pc.ru != NA && pc.rt > 0; pctText(b, aRu, r); txt(12, y + 31, b, F20, r ? useCol((int)aRu) : cGRY); bar(12, y + 44, 98, 8, r ? aRu : 0, useCol((int)aRu));
  if (r) { gb(b, pc.ru); gb(g, pc.rt); char l[32]; snprintf(l, 32, "%s / %s GB", b, g); txtFit(12, y + 62, l, F11, cWHT, 100); } else txt(12, y + 62, "-- / -- GB", F11, cGRY);
  card(y, 72, 122, 114); txt(130, y + 12, "PC POWER", F11, th->title);                                 // right half: whole-PC power estimate and FPS
  bool w = pcOn && aPw >= 0; if (w) snprintf(b, 16, "~%d W", (int)(aPw / 5 + .5f) * 5); else strcpy(b, "-- W"); txt(130, y + 31, b, F20, w ? th->p2 : cGRY);
  rect(130, y + 45, 98, 1, cDIM); bool f = pcOn && pc.fps != NA && pc.fps > 0; if (f) snprintf(b, 12, "%d", pc.fps); else strcpy(b, "--");
  txt(130, y + 58, "FPS", F11, cGRY); txt(228, y + 58, b, F14, f ? cGRN : cGRY, R_);
}
static void graphCard(int y, int base, col_t c) {
  static const char* TB[3] = { "TEMP", "POWER", "LOAD" }; char b[12]; card(y, 112);
  for (int i = 0; i < 3; i++) { int x = 12 + i * 76; if (graphTab == i) box(x, y + 6, 64, 20, 6, th->line, 0, 0); txt(x + 32, y + 16, TB[i], F11, graphTab == i ? cBLK : cGRY, M_); zone(x - 6, y - 2, 76, 34, A_TAB, i); }
  for (int q = 0; q < 3; q++) rect(38, y + 36 + q * 26, 190, 1, C565(30,36,44));
  int lo = 32000, hi = -32000, last = -1; const int16_t* v = hist[base + graphTab];
  for (int i = 0; i < histN; i++) if (v[i] != NA) { if (v[i] < lo) lo = v[i]; if (v[i] > hi) hi = v[i]; last = i; }
  txt(40, y + 102, "5 min ago", F10, cGRY); txt(228, y + 102, "now", F10, cGRY, R_);
  if (last < 0) { txt(134, y + 62, "Collecting data..", F12, cGRY, M_); return; }
  if (graphTab == 2) { lo = 0; hi = 100; } else if (hi - lo < 10) { int m = (hi + lo) / 2; lo = m - 5; hi = m + 5; if (lo < 0) { hi -= lo; lo = 0; } }
  const char* u = graphTab == 0 ? "\xC2\xB0" : graphTab == 2 ? "%" : "";
  snprintf(b, 12, "%d%s", hi, u); txt(35, y + 37, b, F10, cGRY, R_); snprintf(b, 12, "%d%s", lo, u); txt(35, y + 88, b, F10, cGRY, R_);
  float ox = 0, oy = 0; bool have = false;
  for (int i = 0; i < histN; i++) {
    if (v[i] == NA) { have = false; continue; }
    float X = 224 - (histN - 1 - i) * 184.f / (HIST_N - 1), Y = y + 88 - (float)(v[i] - lo) / (hi - lo) * 52;
    if (have) { line(ox, oy, X, Y, 4, c, 60); line(ox, oy, X, Y, 1.6f, c); }
    ox = X; oy = Y; have = true;
  }
  if (have) { disc(ox, oy, 4, c, 120); disc(ox, oy, 2, cWHT); }
}
static void heroCard(const char* name, float a, int u, int t, int mhz, int w, int rpm, int pt, int pw, col_t pc_, bool gpu) {
  char b[40]; int y = 34; card(y, 84); zone(4, y, 232, 84, A_PEAK); txtFit(12, y + 13, name, F11, th->title, 216); meter(42, y + 52, a, u, F14);
  if (!pcOn) { txt(82, y + 46, "PC not connected", F12, cGRY); return; }
  if (t != NA) { snprintf(b, 12, "%d\xC2\xB0""C", t); txt(82, y + 32, b, F20, tmpCol(t)); }
  if (mhz != NA) { ghz(b, mhz); txt(228, y + 32, b, F13, cWHT, R_); }
  if (w != NA) { snprintf(b, 12, "%d W", w); txt(82, y + 52, b, F14, pc_); }
  if (rpm != NA) { if (rpm == 0 && gpu) strcpy(b, "Fan idle"); else snprintf(b, 16, "%d RPM", rpm); txt(228, y + 52, b, F12, rpm == 0 && !gpu ? cRED : th->soft, R_); }
  if (pt != NA || pw != NA) {
    char p[16] = "", q[16] = ""; if (pt != NA) snprintf(p, 16, "%d\xC2\xB0", pt); if (pw != NA) snprintf(q, 16, "%d W", pw);
    snprintf(b, 40, "Peak %s%s%s", p, pt != NA && pw != NA ? " \xC2\xB7 " : "", q); txt(82, y + 71, b, F11, hot(A_PEAK, 0) ? cWHT : cGRY);
  }
}
static void scrCpu() {
  char b[12]; navBar("CPU", "GPU", P_GPU); heroCard(pc.cpu[0] ? pc.cpu : "Processor", aCu, pc.cu, pc.ct, pc.cc, pc.cp, pc.cf, pkCt, pkCp, th->p1, false);
  int y = 122, n = pcOn ? pc.cores : 0; card(y, 78); txt(12, y + 11, "CORES", F10, th->title);
  if (!n) txt(120, y + 44, pcOn ? "Not reported by this PC" : "--", F12, cGRY, M_);
  float st = n ? 216.f / n : 0; int w = (int)(st * .5f + .5f); if (w < 3) w = 3; if (w > 20) w = 20; bool lab = n <= 8; int bh = lab ? 30 : 48;
  for (int i = 0; i < n; i++) {
    int cx = (int)(12 + st * i + st / 2), v = pc.core[i], f = bh * v / 100; rect(cx - w / 2, y + 18, w, bh, C565(24,30,36)); rect(cx - w / 2, y + 18 + bh - f, w, f, useCol(v));
    if (lab) { snprintf(b, 8, "%d", i + 1); txt(cx, y + 57, b, F10, cWHT, M_); snprintf(b, 8, "%d%%", v); txt(cx, y + 69, b, F10, useCol(v), M_); }
  }
  graphCard(204, 0, graphTab == 0 ? cGRN : graphTab == 1 ? th->p1 : th->cool);
}
static void scrGpu() {
  char b[40], g[16]; navBar("GPU", "RAM", P_RAM); heroCard(pc.gpu[0] ? pc.gpu : "Graphics", aGu, pc.gu, pc.gt, pc.gc, pc.gp, pc.gf, pkGt, pkGp, th->p2, true);
  int y = 122; card(y, 78); int ly = y + 15;
  if (pcOn && pc.vu != NA && pc.vt > 0) {
    int p = (int)((int64_t)pc.vu * 100 / pc.vt); txt(12, ly, "VRAM", F12, th->title); bar(52, ly - 5, 132, 11, p, useCol(p)); snprintf(b, 8, "%d%%", p); txt(228, ly, b, F13, useCol(p), R_);
    gb(g, pc.vu); snprintf(b, 32, "%s / %d GB", g, (pc.vt + 512) / 1024); txt(52, ly + 16, b, F11, cWHT); ly += 34;
  } else if (!pcOn) txt(120, y + 39, "--", F12, cGRY, M_);
  if (pcOn && (pc.gh != NA || pc.gm != NA)) {
    int x = 12; if (pc.gh != NA) { txt(x, ly, "Hotspot", F11, cGRY); snprintf(b, 8, "%d\xC2\xB0", pc.gh); txt(62, ly, b, F12, tmpCol(pc.gh)); x = 126; }
    if (pc.gm != NA) { txt(x, ly, "Memory", F11, cGRY); snprintf(b, 8, "%d\xC2\xB0", pc.gm); txt(x == 12 ? 62 : 228, ly, b, F12, tmpCol(pc.gm), x == 12 ? L_ : R_); } ly += 17;
  }
  if (pcOn && pc.gmc != NA) { txt(12, ly, "Memory clock", F11, cGRY); ghz(b, pc.gmc); txt(228, ly, b, F12, cWHT, R_); }
  graphCard(204, 3, graphTab == 0 ? cYEL : graphTab == 1 ? th->p2 : th->cool);
}
static void scrRam() {
  char b[40], g[16]; navBar("RAM", "CPU", P_CPU); int y = 34; bool r = pcOn && pc.ru != NA && pc.rt > 0;
  card(y, 84); txtFit(12, y + 13, pc.ram[0] ? pc.ram : "Memory", F11, th->title, 216); bar(14, y + 26, 160, 15, r ? aRu : 0, useCol((int)aRu)); pctText(b, aRu, r); txt(228, y + 33, b, F20, r ? useCol((int)aRu) : cGRY, R_);
  if (r) { txt(14, y + 55, "Used", F11, cGRY); gb(g, pc.ru); snprintf(b, 16, "%s GB", g); txt(48, y + 55, b, F13, cWHT); gb(g, pc.rt - pc.ru); snprintf(b, 16, "%s GB", g); txt(228, y + 55, b, F13, cWHT, R_); txt(134, y + 55, "Free", F11, cGRY);
    gb(g, pc.rt); snprintf(b, 24, "Total %s GB", g); txt(14, y + 72, b, F11, th->soft); }
  y = 122; card(y, 94); txt(12, y + 12, "TOP APPS", F10, th->title);
  if (!pcOn || !pc.apps) txt(120, y + 50, pcOn ? "Collecting data.." : "--", F12, cGRY, M_);
  else for (int i = 0; i < pc.apps; i++) { int q = y + 31 + i * 23; txtFit(14, q, pc.app[i], F12, cWHT, 72); bar(92, q - 4, 78, 9, pc.appMB[0] ? 100.f * pc.appMB[i] / pc.appMB[0] : 0, th->cool); gb(g, pc.appMB[i]); snprintf(b, 16, "%s GB", g); txt(228, q, b, F12, th->soft, R_); }
  y = 220; card(y, 96); txt(12, y + 12, "DRIVES", F10, th->title);
  if (!pcOn || !pc.drives) { txt(120, y + 50, pcOn ? "Collecting data.." : "--", F12, cGRY, M_); return; }
  int pg = (pc.drives + 1) / 2, st = pg > 1 ? (int)((now_ / 4000) % pg) * 2 : 0; if (pg > 1) for (int i = 0; i < pg; i++) disc(228 - (pg - 1 - i) * 9, y + 12, 2.3f, i * 2 == st ? th->cool : cDIM);
  for (int i = 0; i < 2 && st + i < pc.drives; i++) {
    int k = st + i, q = y + 31 + i * 34, p = pc.drvT[k] > 0 ? (int)((int64_t)pc.drvU[k] * 100 / pc.drvT[k]) : 0; txt(14, q, pc.drv[k], F13, cWHT); snprintf(b, 8, "%d%%", p); txt(40, q, b, F12, useCol(p));
    if (pc.drvT[k] >= 1000) snprintf(b, 32, "%d.%d / %d.%d TB", pc.drvU[k] / 1000, pc.drvU[k] % 1000 / 100, pc.drvT[k] / 1000, pc.drvT[k] % 1000 / 100); else snprintf(b, 32, "%d / %d GB", pc.drvU[k], pc.drvT[k]);
    txt(228, q, b, F12, th->soft, R_); bar(14, q + 10, 212, 9, p, useCol(p));
  }
}
static int daysIn(int m, int y) { static const uint8_t D[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 }; return m == 1 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 29 : D[m]; }
static void wxCard(int y, int h, bool link) {
  char b[40]; card(y, h, 4, 232, true, link && hot(A_GO, P_WEATHER)); int m = y + h / 2; if (link) { zone(4, y, 232, h, A_GO, P_WEATHER); chev(226, m, th->line); }
  if (!cfg.places) { txt(120, m - 8, "Weather is not set up", F13, cWHT, M_); txt(120, m + 10, "Settings > Location", F11, cGRY, M_); return; }
  txtFit(124, m - 13, cfg.pl[cfg.place].name, F13, cWHT, 94);
  if (!wx.ok) { txt(60, m, "--\xC2\xB0", F28, cGRY, M_); txt(124, m + 4, wifiUp ? "Loading.." : "No Wi-Fi", F11, cGRY); return; }
  wxIcon(30, m, wx.code, wx.day, false); snprintf(b, 12, "%d\xC2\xB0", wx.temp); txt(56, m, b, F28, wxCol(wx.temp)); txt(124, m + 3, wxWord(wx.code), F11, th->soft); snprintf(b, 40, "%d%%  \xC2\xB7  %d km/h", wx.hum, wx.wind); txt(124, m + 18, b, F11, th->soft);
}
static void scrDesk() {
  static const char* WD[7] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
  static const char* MO[12] = { "January","February","March","April","May","June","July","August","September","October","November","December" };
  char b[40];
  if (nightView()) {
    col_t c = C565(150,18,14), e = C565(104,14,12); clockText(b, clk.h, clk.m, false); txt(120, 138, b, F72, c, M_); txt(120, 196, clk.h < 12 ? "AM" : "PM", F20, e, M_);
    if (wx.ok) snprintf(b, 40, "%.3s %d %.3s  \xC2\xB7  %d\xC2\xB0", WD[clk.wday], clk.mday, MO[clk.mon], wx.temp); else snprintf(b, 40, "%.3s %d %.3s", WD[clk.wday], clk.mday, MO[clk.mon]);
    txt(120, 226, b, F14, e, M_); zone(0, 0, 240, 320, A_SWALLOW); return;
  }
  topBar(true);
  if (!clk.ok) { txt(120, 68, "--:--", F58, cGRY, M_); txt(120, 112, wifiUp ? "Setting the clock.." : "Connect Wi-Fi or a PC", F13, cGRY, M_); wxCard(126, 58, true); return; }
  clockText(b, clk.h, clk.m, false); int w = textW(b, F58), x = 120 - (w + 8 + 26) / 2; txt(x, 68, b, F58, cWHT); txt(x + w + 8, 82, clk.h < 12 ? "AM" : "PM", F20, th->cool);
  snprintf(b, 40, "%s, %d %s", WD[clk.wday], clk.mday, MO[clk.mon]); txt(120, 112, b, F14, th->title, M_); wxCard(126, 58, true);
  int y = 188; card(y, 128); snprintf(b, 40, "%s %d", MO[clk.mon], clk.year); txt(120, y + 12, b, F12, cRED, M_);
  static const char* D2[7] = { "Su","Mo","Tu","We","Th","Fr","Sa" }; for (int i = 0; i < 7; i++) txt(27 + i * 31, y + 27, D2[i], F10, th->cool, M_);
  int first = (clk.wday - (clk.mday - 1) % 7 + 7) % 7, n = daysIn(clk.mon, clk.year), rows = (first + n + 6) / 7; float rh = rows > 5 ? 14.6f : 17.f;
  for (int d = 1; d <= n; d++) { int k = first + d - 1, cx = 27 + (k % 7) * 31, cy = (int)(y + 43 + (k / 7) * rh); if (d == clk.mday) box(cx - 11, cy - 7, 22, 15, 5, cRED, 0, 0); snprintf(b, 8, "%d", d); txt(cx, cy, b, F11, cWHT, M_); }
}
static void scrWeather() {
  char b[16]; navBar("WEATHER", 0, 0); wxCard(34, 62, false); int y = 100; card(y, 104); txt(12, y + 12, "NEXT 24 HOURS", F10, th->title); txt(228, y + 12, "Open-Meteo.com", F10, cGRY, R_);      // credit asked for by the weather licence, please keep it
 
  if (!wx.ok) { txt(120, y + 54, "Waiting for the forecast", F12, cGRY, M_); card(208, 108); return; }
  int lo = 999, hi = -999, n = 0; for (int i = 0; i < 7; i++) if (i * 4 < wx.hours) { int v = wx.hourly[i * 4]; if (v < lo) lo = v; if (v > hi) hi = v; n++; }
  if (hi - lo < 4) hi = lo + 4;
  #define WY(i) (y + 76 - (wx.hourly[(i) * 4] - lo) * 34.f / (hi - lo))
  for (int i = 1; i < n; i++) { line(24 + (i - 1) * 32, WY(i - 1), 24 + i * 32, WY(i), 4, th->cool, 60); line(24 + (i - 1) * 32, WY(i - 1), 24 + i * 32, WY(i), 1.7f, th->cool); }
  for (int i = 0; i < n; i++) { int X = 24 + i * 32; disc(X, WY(i), 2.4f, cWHT); snprintf(b, 8, "%d\xC2\xB0", wx.hourly[i * 4]); txt(X, (int)WY(i) - 11, b, F10, cWHT, M_); int h = (wx.hour0 + i * 4) % 24, q = h % 12 ? h % 12 : 12; if (i) snprintf(b, 8, "%d%s", q, h < 12 ? "AM" : "PM"); else strcpy(b, "Now"); txt(X, y + 93, b, F10, cGRY, M_); }
  #undef WY
  static const char* W3[7] = { "Sun","Mon","Tue","Wed","Thu","Fri","Sat" }; y = 208; card(y, 108); int a = 999, z = -999; for (int i = 0; i < wx.days; i++) { if (wx.dMin[i] < a) a = wx.dMin[i]; if (wx.dMax[i] > z) z = wx.dMax[i]; } if (z <= a) z = a + 1;
  for (int i = 0; i < wx.days; i++) {
    int q = y + 19 + i * 35; snprintf(b, 12, "%s %d", W3[wx.dDay[i]], wx.dNum[i]); txt(14, q, b, F13, cWHT); wxIcon(96, q, wx.dCode[i], true, true); snprintf(b, 8, "%d\xC2\xB0", wx.dMin[i]); txt(148, q, b, F13, th->cool, R_); snprintf(b, 8, "%d\xC2\xB0", wx.dMax[i]); txt(228, q, b, F13, cYEL, R_);
    int x0 = 154 + (wx.dMin[i] - a) * 44 / (z - a), x1 = 154 + (wx.dMax[i] - a) * 44 / (z - a); box(154, q - 3, 44, 6, 3, cDIM, 0, 0); box(x0, q - 3, x1 - x0 < 6 ? 6 : x1 - x0, 6, 3, th->line, 0, 0);
  }
}
static void scrSettings() {
  char v[6][34], a[8], b[8]; navBar("SETTINGS", 0, 0, "HOME"); zone(80, 0, 90, 34, A_MAINT);
  snprintf(v[0], 34, "%s", wifiUp ? wifiName : cfg.nets ? "Not connected" : "Set up"); if (cfg.autoBright) strcpy(v[1], "Auto"); else snprintf(v[1], 34, "%d%%", cfg.dayLevel);
  strcpy(v[2], cfg.autoSwitch ? "ON" : "OFF"); hourText(a, cfg.nightStart); hourText(b, cfg.nightEnd); if (cfg.nightOn) snprintf(v[3], 34, "%s - %s", a, b); else strcpy(v[3], "OFF"); strcpy(v[4], th->name); snprintf(v[5], 34, "%s", cfg.places ? cfg.pl[cfg.place].name : "Set up");
  static const char* N[6] = { "WI-FI","BRIGHTNESS","AUTO SWITCH","NIGHT MODE","THEME","LOCATION" }; static const uint8_t G[6] = { P_WIFI, P_BRIGHT, P_AUTO, P_NIGHT, P_THEME, P_LOC };
  for (int i = 0; i < 6; i++) {
    int x = 4 + (i % 2) * 118, y = 34 + (i / 2) * 74, cx = x + 57, cy = y + 19; card(y, 70, x, 114, true, hot(A_GO, G[i])); zone(x, y, 114, 73, A_GO, G[i]); col_t c = th->line;
    if (i == 0) wifiIcon(cx, cy + 7, c); if (i == 1) sun(cx, cy, 6);
    if (i == 2) { line(cx - 12, cy - 5, cx + 8, cy - 5, 2.4f, c); tri(cx + 13, cy - 5, cx + 5, cy - 11, cx + 5, cy + 1, c); line(cx + 12, cy + 6, cx - 8, cy + 6, 2.4f, c); tri(cx - 13, cy + 6, cx - 5, cy, cx - 5, cy + 12, c); }
    if (i == 3) moonIcon(cx, cy, 10, C565(200,210,225), th->card); if (i == 4) { disc(cx - 15, cy, 6, C565(0,214,240)); disc(cx, cy, 6, C565(255,90,200)); disc(cx + 15, cy, 6, C565(220,224,230)); }
    if (i == 5) { disc(cx, cy - 3, 8, cRED); tri(cx - 7, cy, cx + 7, cy, cx, cy + 12, cRED); disc(cx, cy - 3, 3, th->card); }
    txt(cx, y + 41, N[i], F12, th->title, M_); txtFit(cx, y + 58, v[i], F12, i == 2 && cfg.autoSwitch ? cGRN : cWHT, 104, M_);
  }
  bool r = upState == U_READY; card(256, 60, 4, 232, true, hot(A_GO, P_UPDATE)); zone(4, 256, 232, 64, A_GO, P_UPDATE); updateIcon(32, 286, r ? cGRN : th->line);
  txt(58, 275, "SOFTWARE UPDATE", F12, th->title); char u[32]; snprintf(u, 32, r ? "Version %s is ready" : "Version %s", r ? upNew : FW_VERSION); txt(58, 296, u, F12, r ? cGRN : cWHT); chev(222, 286, th->line);
}
static void updateScreen() {
  char b[40]; bool busy = upState == U_LOAD || upState == U_DONE;
  if (busy) { txt(120, 15, "SOFTWARE UPDATE", F13, th->title, M_); rect(0, 30, 240, 1, cDIM); } else navBar("UPDATE", 0, 0);      // no way out while it installs
  if (upState == U_CHECK) { for (int i = 0; i < 3; i++) ring(120, 130, 14 + ((now_ / 16 + i * 16) % 48), 1.8f, th->line); updateIcon(120, 130, cWHT); txt(120, 216, "Asking GitHub..", F14, cWHT, M_); return; }
  if (upState == U_READY) {
    card(38, 150); txt(120, 58, "NEW VERSION", F11, th->title, M_); txt(120, 86, upNew, F28, cGRN, M_); snprintf(b, 40, "You have %s  \xC2\xB7  %d.%d MB", FW_VERSION, upSize / 1000000, upSize % 1000000 / 100000); txt(120, 114, b, F11, cGRY, M_);
    const char* p = upNote; for (int l = 0; l < 3 && *p; l++) {             // short note, wrapped at the spaces
      int n = 0, cut = 0; for (; p[n] && n < 39; n++) { b[n] = p[n]; b[n + 1] = 0; if (textW(b, F12) > 212) break; if (!p[n + 1] || p[n + 1] == ' ') cut = n + 1; }
      if (!cut) cut = n ? n : 1; memcpy(b, p, cut); b[cut] = 0; txt(120, 136 + l * 17, b, F12, cWHT, M_); p += cut; while (*p == ' ') p++;
    }
    button(6, 198, 228, 56, "UPDATE NOW", F16, A_UPGO, 0, cGRN); button(6, 264, 228, 46, "LATER", F14, A_BACK); return;
  }
  if (upState == U_LOAD) {
    snprintf(b, 40, "Installing %s", upNew); txt(120, 76, b, F16, cWHT, M_); snprintf(b, 40, "%d", (int)upPct); int w = textW(b, F58), x = 120 - (w + 28) / 2; txt(x, 132, b, F58, th->cool); txt(x + w + 6, 145, "%", F20, th->cool); bar(20, 186, 200, 14, upPct, th->cool);
    snprintf(b, 40, "%d of %d KB", (int)((int64_t)upSize * upPct / 100000), upSize / 1000); txt(120, 218, b, F12, cGRY, M_); txt(120, 268, "Keep the power connected", F13, cYEL, M_); return;
  }
  if (upState == U_DONE) { ring(120, 126, 44, 6, cGRN); line(100, 127, 114, 142, 6, cGRN); line(114, 142, 142, 110, 6, cGRN); txt(120, 204, "Installed", F20, cWHT, M_); txt(120, 232, "Restarting..", F13, th->soft, M_); return; }
  card(38, 108); txt(120, 58, "INSTALLED VERSION", F11, th->title, M_); txt(120, 90, FW_VERSION, F28, cWHT, M_);
  if (upState == U_LATEST) txt(120, 124, "You have the latest version", F12, cGRN, M_); else if (upState == U_FAIL) txtFit(120, 124, upMsg, F12, cORG, 216, M_); else txt(120, 124, "Checked once a day", F12, cGRY, M_);
  button(6, 158, 228, 56, upState == U_FAIL ? "TRY AGAIN" : "CHECK NOW", F16, A_UPCHECK); txt(120, 242, "Your Wi-Fi, city and settings", F12, cGRY, M_); txt(120, 260, "stay as they are", F12, cGRY, M_);
}
static void scrWifi() {
  char b[40]; navBar("WI-FI", 0, 0); card(38, 76); wifiIcon(32, 82, wifiUp ? cGRN : cOFF, wifiUp ? wifiRssi : -40);
  if (wifiUp) { txtFit(58, 65, wifiName, F16, cWHT, 168); snprintf(b, 40, "Connected \xC2\xB7 %s", wifiRssi > -60 ? "Strong" : wifiRssi > -72 ? "Good" : "Weak"); txt(58, 87, b, F12, cGRN); }
  else { txt(58, 65, "Not connected", F16, cWHT); txt(58, 87, cfg.nets ? "Looking for saved networks" : "Add your first network", F11, cGRY); }
  card(122, 48, 4, 232, true, hot(A_GO, P_WIFI_SAVED)); zone(4, 120, 232, 52, A_GO, P_WIFI_SAVED); txt(16, 146, "Saved networks", F14, cWHT); snprintf(b, 8, "%d", cfg.nets); txt(212, 146, b, F14, th->soft, R_); chev(224, 146, th->line);
  button(6, 182, 228, 52, "+  ADD NETWORK (QR)", F14, A_GO, P_WIFI_ADD); txt(120, 256, "2.4 GHz networks only", F11, cGRY, M_);
}
static void listRows(int n, bool nets) {
  if (!n) txt(120, 120, nets ? "No saved networks yet" : "No saved places yet", F13, cGRY, M_);
  for (int i = 0; i < n; i++) {
    int y = 38 + i * 50; bool cur = nets ? (wifiUp && !strcmp(cfg.net[i].ssid, wifiName)) : i == cfg.place; int act = nets ? A_NET : A_PLACE, del = nets ? A_NETDEL : A_PLACEDEL;
    card(y, 46, 4, 232, true, hot(act, i));
    if (askDelete == i) { txtFit(14, y + 23, "Remove?", F13, cWHT, 80); button(98, y + 7, 60, 32, "YES", F12, del, i, cRED); button(168, y + 7, 60, 32, "NO", F12, A_TAB, 9); continue; }
    zone(4, y, 176, 46, act, i); if (cur) disc(18, y + 23, 4, cGRN); else ring(18, y + 23, 3.6f, 1.4f, cGRY);
    if (nets) txtFit(32, y + 23, cfg.net[i].ssid, F13, cWHT, 148); else { txtFit(32, y + 16, cfg.pl[i].name, F13, cWHT, 148); txtFit(32, y + 33, cfg.pl[i].region, F10, th->soft, 148); }
    line(204, y + 17, 216, y + 29, 2, cGRY); line(216, y + 17, 204, y + 29, 2, cGRY); zone(184, y, 56, 46, A_STEP, 100 + i);
  }
  txt(120, 302, nets ? "Tap to connect  \xC2\xB7  X to remove" : "Tap to use  \xC2\xB7  X to remove", F11, cGRY, M_);
}
static void scrQr(bool wifi) {
  char b[48]; navBar(wifi ? "ADD NETWORK" : "ADD CITY", 0, 0);
  if (wifi && joinState == 2) { ring(120, 130, 44, 6, cGRN); line(100, 131, 114, 146, 6, cGRN); line(114, 146, 142, 114, 6, cGRN); txt(120, 206, "Connected", F20, cWHT, M_); txtFit(120, 232, wifiName, F13, th->soft, 220, M_); return; }
  if (!wifi && cityState == 2) { ring(120, 130, 44, 6, cGRN); line(100, 131, 114, 146, 6, cGRN); line(114, 146, 142, 114, 6, cGRN); txtFit(120, 206, cfg.pl[cfg.place].name, F20, cWHT, 220, M_); txt(120, 232, "City saved", F13, th->soft, M_); return; }
  if (!wifi && !wifiUp) { txt(120, 130, "Connect Wi-Fi first", F16, cWHT, M_); txt(120, 154, "Settings > Wi-Fi", F12, cGRY, M_); return; }
  if (!qrText[0]) { txt(120, 150, "Getting ready..", F14, cGRY, M_); for (int i = 0; i < 3; i++) ring(120, 100, 10 + ((now_ / 12 + i * 14) % 42), 1.6f, th->line); return; }
  drawQR(120, 38, qrText); int y = 38 + (qrN + 6) * 4 + 12;
  txt(120, y, "Scan with your phone camera", F13, cWHT, M_); txt(120, y + 19, wifi ? "1 Join   2 Pick Wi-Fi   3 Password" : "Phone must be on the same Wi-Fi", F11, th->soft, M_);
  card(y + 32, 42); txt(120, y + 45, wifi ? "Page not opening? Visit" : "Then type the first letters", F11, cGRY, M_); txt(120, y + 61, wifi ? "192.168.4.1" : "and pick your city", F13, th->cool, M_);
  const char* s = !wifi ? "Waiting for phone.." : joinState == 1 ? "Connecting.." : joinState == 3 ? "Wrong password, try again" : joinState == 4 ? "Could not connect, try again" : 0; if (!s) { snprintf(b, 48, "Waiting for phone.."); s = b; } txt(120, y + 90, s, F12, joinState >= 3 && wifi ? cRED : th->title, M_);
}
static void scrBright() { char b[8]; navBar("BRIGHTNESS", 0, 0); toggleRow("Auto", cfg.autoBright, 0); card(96, 116); snprintf(b, 8, "%d%%", cfg.dayLevel); stepper(108, cfg.autoBright ? "Day" : "Level", b, 0); if (cfg.autoBright) { snprintf(b, 8, "%d%%", cfg.nightLevel); stepper(166, "Night", b, 1); }
  txt(120, 234, "Night level follows Night Mode", F11, cGRY, M_); txt(120, 250, "start and end times", F11, cGRY, M_); }
static void scrAuto() { char b[12]; navBar("AUTO SWITCH", 0, 0); toggleRow("Auto switch", cfg.autoSwitch, 1); card(96, 84); disc(22, 120, 5, cGRN); txt(36, 120, "PC on", F13, cWHT); txt(226, 120, "Sensors", F13, th->cool, R_); ring(22, 154, 4.4f, 1.4f, cGRY); txt(36, 154, "PC off", F13, cWHT); txt(226, 154, "Desk Mode", F13, th->cool, R_); chev(120, 120, th->line); chev(120, 154, th->line);
  card(188, 60); snprintf(b, 12, "%d sec", cfg.waitSec); stepper(202, "Wait", b, 2); }
static void scrNight() { char b[8]; navBar("NIGHT MODE", 0, 0); toggleRow("Night mode", cfg.nightOn, 2); card(96, 116); hourText(b, cfg.nightStart); stepper(108, "Start", b, 3); hourText(b, cfg.nightEnd); stepper(166, "End", b, 4); moonIcon(22, 240, 8, C565(170,30,24), cBLK); txt(40, 232, "Dim red clock", F12, cWHT); txt(40, 248, "Tap the screen to wake it", F11, cGRY); }
static void scrTheme() { navBar("THEME", 0, 0);
  for (int i = 0; i < 3; i++) { int y = 38 + i * 70; const Theme& t = THEMES[i]; bool on = i == cfg.theme; card(y, 64, 4, 232, on, hot(A_THEME, i)); zone(4, y, 232, 68, A_THEME, i); ring(24, y + 32, 7, 1.6f, on ? th->cool : cGRY); if (on) disc(24, y + 32, 4, th->cool); txt(44, y + 32, t.name, F16, cWHT);
    box(136, y + 20, 24, 24, 5, t.cool, 0, 0); box(167, y + 20, 24, 24, 5, i == 2 ? t.line : t.title, 0, 0); box(198, y + 20, 24, 24, 5, i == 2 ? t.p1 : t.p2, 0, 0); }
  txt(120, 264, "Tap to preview live", F12, cGRY, M_); }
static void scrLoc() { char b[8]; navBar("LOCATION", 0, 0); card(38, 56);
  if (cfg.places) { disc(22, 66, 5, cGRN); txtFit(36, 58, cfg.pl[cfg.place].name, F16, cWHT, 192); txtFit(36, 77, cfg.pl[cfg.place].region, F11, th->soft, 192); } else { txt(120, 58, "No city yet", F16, cWHT, M_); txt(120, 78, "Detect it or add one below", F11, cGRY, M_); }
  card(102, 46, 4, 232, true, hot(A_GO, P_LOC_SAVED)); zone(4, 100, 232, 50, A_GO, P_LOC_SAVED); txt(16, 125, "Saved places", F14, cWHT); snprintf(b, 8, "%d", cfg.places); txt(212, 125, b, F14, th->soft, R_); chev(224, 125, th->line);
  button(6, 158, 228, 48, "DETECT MY CITY", F14, A_DETECT); button(6, 216, 228, 48, "+  ADD CITY (QR)", F14, A_GO, P_LOC_ADD); }
static void scrGuess() { char b[48]; navBar("LOCATION", 0, 0);
  if (cityState == 1) { for (int i = 0; i < 3; i++) ring(120, 130, 12 + ((now_ / 12 + i * 20) % 60), 1.8f, th->line); disc(120, 130, 5, cRED); txt(120, 226, "Finding your city..", F14, cWHT, M_); return; }
  if (cityState == 3) { txt(120, 120, "Could not find your city", F14, cWHT, M_); txt(120, 142, wifiUp ? "Please add it by QR instead" : "Wi-Fi is not connected", F12, cGRY, M_); button(6, 190, 228, 48, "+  ADD CITY (QR)", F14, A_GO, P_LOC_ADD); return; }
  txt(120, 74, "Are you in", F14, cGRY, M_); snprintf(b, 48, "%s?", guess.name); txtFit(120, 104, b, F20, cWHT, 228, M_); txtFit(120, 130, guess.region, F12, th->soft, 228, M_); button(6, 162, 228, 52, "YES, USE THIS", F14, A_GUESS_OK, 0, cGRN); button(6, 226, 228, 52, "NO, ADD BY QR", F14, A_GO, P_LOC_ADD); }
static void scrMaint() { navBar("MAINTENANCE", 0, 0); button(6, 46, 228, 52, "CALIBRATE TOUCH", F14, A_GO, P_CALIB); button(6, 112, 228, 52, "RESTART", F14, A_RESTART); button(6, 178, 228, 52, askReset ? "TAP AGAIN TO ERASE" : "FACTORY RESET", F14, A_RESET, 0, cRED); txt(120, 252, "Factory reset erases Wi-Fi,", F11, cGRY, M_); txt(120, 268, "cities and paired PCs", F11, cGRY, M_); }
static void scrCalib() { int x = calStep ? 216 : 24, y = calStep ? 296 : 24; ring(x, y, 10, 2, th->line); rect(x - 14, y, 29, 1, cWHT); rect(x, y - 14, 1, 29, cWHT); txt(120, 150, "Touch the centre of", F14, cWHT, M_); txt(120, 170, "the cross with a stylus", F14, cWHT, M_); txt(120, 196, calStep ? "2 of 2" : "1 of 2", F12, cGRY, M_); }
static void scrPair() { char b[40]; navBar("NEW PC", 0, 0); txtFit(120, 76, pairName[0] ? pairName : "A PC", F16, cWHT, 220, M_); txt(120, 98, "wants to connect", F13, cGRY, M_); card(118, 86); if (strlen(pairCode) == 4) { snprintf(b, 40, "%c %c %c %c", pairCode[0], pairCode[1], pairCode[2], pairCode[3]); char d[2] = { 0, 0 }; for (int i = 0; i < 4; i++) { d[0] = pairCode[i]; txt(48 + i * 48, 161, d, F58, th->cool, M_); } }
  txt(120, 228, "Type this code in the", F13, cWHT, M_); txt(120, 246, "Desk Deck app on that PC", F13, cWHT, M_); txt(120, 278, "Not you? Tap BACK", F11, cGRY, M_); }

static void drawPage() {
  zoneN = 0; offY = 0;
  switch (page) {
    case P_HOME: scrHome(); break; case P_SENSORS: scrSensors(); break; case P_CPU: scrCpu(); break; case P_GPU: scrGpu(); break; case P_RAM: scrRam(); break;
    case P_DESK: scrDesk(); break; case P_WEATHER: scrWeather(); break; case P_SETTINGS: scrSettings(); break; case P_WIFI: scrWifi(); break; case P_WIFI_ADD: scrQr(true); break;
    case P_WIFI_SAVED: navBar("SAVED WI-FI", 0, 0); listRows(cfg.nets, true); break; case P_BRIGHT: scrBright(); break; case P_AUTO: scrAuto(); break; case P_NIGHT: scrNight(); break;
    case P_THEME: scrTheme(); break; case P_LOC: scrLoc(); break; case P_LOC_SAVED: navBar("SAVED PLACES", 0, 0); listRows(cfg.places, false); break; case P_LOC_ADD: scrQr(false); break;
    case P_LOC_GUESS: scrGuess(); break; case P_MAINT: scrMaint(); break; case P_CALIB: scrCalib(); break; case P_PAIR: scrPair(); break; case P_UPDATE: updateScreen(); break;
  }
}
static void drawBand(int i) { bandY = i * BAND_H; memset(band, 0, sizeof(band)); drawPage(); }

// ---------------------------------------------------------------- start-up screen: THE CIRCUIT
#define BOOT_TITLE "HS-X1"                // printed on the chip
#define BOOT_NO    "No. 001"              // small line on the chip
#define BOOT_LINE  "designed & built by"  // small line at the top
#define BOOT_TOP   "HANISH"               // letters above the chip (capitals, up to 6)
#define BOOT_LOW   "SINGH"                // letters below the chip (capitals, up to 6)
#define BOOT_MS    3000                   // how long it stays, in milliseconds (0 = off)
struct BootPt { float x, y; };
static void bootTrack(const BootPt* q, int n, float f, float wd, col_t c, bool spark) {      // draw the first f (0..1) of a track
  float total = 0, done = 0; BootPt e = q[0];
  for (int i = 1; i < n; i++) total += fabsf(q[i].x - q[i - 1].x) + fabsf(q[i].y - q[i - 1].y);
  float want = f * total;
  for (int i = 1; i < n && done < want; i++) {
    float l = fabsf(q[i].x - q[i - 1].x) + fabsf(q[i].y - q[i - 1].y); if (l < 0.01f) continue;
    float k = done + l > want ? (want - done) / l : 1;
    e.x = q[i - 1].x + (q[i].x - q[i - 1].x) * k; e.y = q[i - 1].y + (q[i].y - q[i - 1].y) * k;
    line(q[i - 1].x, q[i - 1].y, e.x, e.y, wd, c); done += l;
  }
  if (spark && f > 0 && f < 1) { disc(e.x, e.y, 7, c, 110); disc(e.x, e.y, 3, cWHT); }
}
static void drawBoot(int i, uint32_t t) {                       // t = milliseconds since the start
  bandY = i * BAND_H; offY = 0;
  const col_t board = C565(3, 20, 16), dim = C565(14, 62, 48), gold = C565(255, 196, 70), pin = C565(170, 175, 180);
  rect(0, 0, SCR_W, SCR_H, board);
  float p = clampf(t / (BOOT_MS * 0.9f + 1), 0, 1);
  txt(120, 18, BOOT_LINE, F11, C565(130, 160, 150), M_);
  static const char* const word[2] = { BOOT_TOP, BOOT_LOW };
  int order = 0;
  for (int r = 0; r < 2; r++) {
    int n = (int)strlen(word[r]), s = r ? 1 : -1; if (n > 6) n = 6;
    for (int k = 0; k < n; k++, order++) {
      float o = k - (n - 1) / 2.f, lx = 120 + o * 38, px0 = 120 + o * 12, lane = 8 + ((n - 1) / 2.f - fabsf(o)) * 9;
      float y0 = 162 + s * 46, y1 = 162 + s * (46 + lane), y2 = 162 + s * 84, c = fabsf(lx - px0) < 6 ? 0 : 4, dx = lx > px0 ? c : -c;
      BootPt q[6] = { { px0, y0 }, { px0, y1 - s * c }, { px0 + dx, y1 }, { lx - dx, y1 }, { lx, y1 + s * c }, { lx, y2 } };
      float f = clampf((p * 1.35f - order * 0.085f) / 0.32f, 0, 1); bool lit = f >= 1;
      bootTrack(q, 6, 1, 2.2f, dim, false); bootTrack(q, 6, f, 2.6f, gold, true);
      disc(lx, y2, 5, lit ? gold : dim); disc(lx, y2, 2, board);
      char b[2] = { word[r][k], 0 }; int ly = 162 + s * 106;
      if (lit) disc(lx, ly, 17, C565(150, 100, 20), 70);
      txt((int)lx, ly, b, F28, lit ? C565(255, 226, 150) : C565(22, 74, 58), M_);
      line(px0, 162 + s * 38, px0, 162 + s * 46, 4, pin);
    }
  }
  for (int k = 0; k < 6; k++) { float y = 162 + (k - 2.5f) * 12; line(74, y, 82, y, 4, pin); line(158, y, 166, y, 4, pin); }
  box(80, 122, 80, 80, 6, C565(22, 24, 28), C565(70, 76, 84), 1.5f); disc(90, 132, 2.5f, C565(90, 96, 104));
  txt(120, 157, BOOT_TITLE, F16, cWHT, M_); txt(120, 177, BOOT_NO, F11, cGRY, M_);
}

// ---------------------------------------------------------------- touch
static void addPlace(const Place& p) {
  int k = -1; for (int i = 0; i < cfg.places; i++) if (!strcmp(cfg.pl[i].name, p.name) && !strcmp(cfg.pl[i].region, p.region)) k = i;
  if (k < 0) { if (cfg.places == MAX_PLACES) { for (int i = 0; i + 1 < MAX_PLACES; i++) cfg.pl[i] = cfg.pl[i + 1]; cfg.places--; } k = cfg.places++; cfg.pl[k] = p; }
  cfg.place = (uint8_t)k; wx.ok = false; hookSave(); hookWeatherNow();
}
static void doAct(int act, int arg) {
  dirty = true;
  switch (act) {
    case A_GO: go((Page)arg); break;
    case A_BACK: go(parentOf(page)); break;
    case A_TAB: if (arg == 9) askDelete = -1; else graphTab = arg; break;
    case A_TOGGLE: if (arg == 0) cfg.autoBright ^= 1; if (arg == 1) cfg.autoSwitch ^= 1; if (arg == 2) cfg.nightOn ^= 1; hookSave(); break;
    case A_STEP: {
      if (arg >= 100) { askDelete = arg - 100; break; }
      int d = (arg & 1) ? 1 : -1;
      switch (arg / 2) {
        case 0: cfg.dayLevel = (uint8_t)clampi(cfg.dayLevel + 10 * d, 10, 100); break; case 1: cfg.nightLevel = (uint8_t)clampi(cfg.nightLevel + 5 * d, 5, 100); break; case 2: cfg.waitSec = (uint8_t)clampi(cfg.waitSec + 5 * d, 5, 60); break;
        case 3: cfg.nightStart = (uint8_t)((cfg.nightStart + 24 + d) % 24); break; case 4: cfg.nightEnd = (uint8_t)((cfg.nightEnd + 24 + d) % 24); break;
      }
      hookSave(); break; }
    case A_THEME: cfg.theme = (uint8_t)arg; th = &THEMES[arg]; hookSave(); break;
    case A_NET: hookWifiJoin(arg); go(P_WIFI); break;
    case A_NETDEL: hookWifiForget(arg); askDelete = -1; break;
    case A_PLACE: cfg.place = (uint8_t)arg; wx.ok = false; hookSave(); hookWeatherNow(); go(P_LOC); break;
    case A_PLACEDEL: for (int i = arg; i + 1 < cfg.places; i++) cfg.pl[i] = cfg.pl[i + 1]; if (cfg.places) cfg.places--; if (cfg.place > arg || cfg.place >= cfg.places) cfg.place = cfg.place ? cfg.place - 1 : 0; askDelete = -1; wx.ok = false; hookSave(); hookWeatherNow(); break;
    case A_DETECT: cityState = 1; hookCityDetect(); go(P_LOC_GUESS); break;
    case A_GUESS_OK: addPlace(guess); go(P_LOC); break;
    case A_UPCHECK: hookUpdateCheck(); break;
    case A_UPGO: hookUpdateInstall(); break;
    case A_RESTART: hookRestart(); break;
    case A_RESET: if (askReset) hookFactoryReset(); else askReset = true; break;
    default: break;
  }
}
static void uiTouch(bool down, int x, int y, float rawX, float rawY) {
  static bool was = false, used = false; static int bx, by; static uint32_t t0, rep, upAt = 0;
  if (down) {
    lastTouch = now_;
    if (!was) {
      if (now_ - upAt < 60) return;                      // ignore contact bounce
      was = true; used = false; t0 = now_; rep = now_; pressing = false;
      if (page == P_CALIB) { used = true; calRaw[calStep][0] = rawX; calRaw[calStep][1] = rawY; dirty = true;
        if (calStep++ == 1) {
          float sx = (calRaw[1][0] - calRaw[0][0]) / 192.f, sy = (calRaw[1][1] - calRaw[0][1]) / 272.f;      // crosses at 24,24 and 216,296
          if (fabsf(sx) > 4 && fabsf(sy) > 4) { cfg.cx0 = calRaw[0][0] - 24 * sx; cfg.cx1 = cfg.cx0 + 240 * sx; cfg.cy0 = calRaw[0][1] - 24 * sy; cfg.cy1 = cfg.cy0 + 320 * sy; hookSave(); go(P_MAINT); } else calStep = 0;
        } return; }
      if (nightView()) { used = true; wakeUntil = now_ + 20000; dirty = true; pageChanged = true; return; }
      if (page == P_DESK) wakeUntil = now_ + 20000;
      for (int i = 0; i < zoneN; i++) { Zone& z = zones[i]; if (x >= z.x && x < z.x + z.w && y >= z.y && y < z.y + z.h) { pressAct = z.act; pressArg = z.arg; bx = i; by = 0; pressing = true; dirty = true; break; } }
    } else if (pressing && !used) {
      uint32_t held = now_ - t0;
      if (pressAct == A_MAINT && held > 3000) { used = true; pressing = false; go(P_MAINT); }
      if (pressAct == A_PEAK && held > 2000) { used = true; pressing = false; if (page == P_CPU) pkCt = pkCp = NA; else pkGt = pkGp = NA; dirty = true; }
      if (pressAct == A_STEP && pressArg < 100 && held > 550 && now_ - rep > 180) { rep = now_; doAct(pressAct, pressArg); by = 1; }
    }
  } else if (was) {
    was = false; upAt = now_; bool fire = pressing && !used && !by; pressing = false; dirty = true;
    if (fire && pressAct != A_MAINT && pressAct != A_PEAK) doAct(pressAct, pressArg);
  }
  (void)bx;
}

// ---------------------------------------------------------------- called for every new PC reading
static void uiPcSample() {
  bool first = !pcOn; pcLast = now_ ? now_ : 1; pcOn = true; lossDone = false;
  pulseAdd(puC, pc.cp != NA ? pc.cp : pc.cu); pulseAdd(puG, pc.gp != NA ? pc.gp : pc.gu);      // no power sensor? use load
  if (pc.ct != NA && pc.ct > pkCt) pkCt = pc.ct; if (pc.cp != NA && pc.cp > pkCp) pkCp = pc.cp; if (pc.gt != NA && pc.gt > pkGt) pkGt = pc.gt; if (pc.gp != NA && pc.gp > pkGp) pkGp = pc.gp;
  if (first) { dirty = true; if (page == P_HOME) lastTouch = now_;                        // let Home change its layout first; it moves on to Sensors by itself later
    else if (cfg.autoSwitch && (page == P_DESK || page == P_WEATHER)) go(P_SENSORS); }
}
static void uiNewPc() { pkCt = pkCp = pkGt = pkGp = NA; histN = 0; puC.n = puG.n = 0; pc.apps = pc.drives = 0; }
static void pcClear() { memset(&pc, 0, sizeof(pc)); pc.cu = pc.ct = pc.cc = pc.cp = pc.cf = pc.gu = pc.gt = pc.gc = pc.gp = pc.gf = pc.gh = pc.gm = pc.gmc = pc.vu = pc.vt = pc.ru = pc.rt = pc.fps = NA; pc.cpk = 90; pc.gpk = 150; }

// ---------------------------------------------------------------- called on every loop; true = redraw needed
static bool uiTick(uint32_t t) {
  static uint32_t prev = 0, lastDraw = 0; static int lastMin = -1; float dt = clampf((t - prev) / 1000.f, 0, .2f); prev = t; now_ = t;
  if (pcOn && t - pcLast > (uint32_t)clampi(cfg.waitSec, 5, 10) * 1000) { pcOn = pcOld = false; dirty = true; }      // keep the last values through a short gap
  int quiet = page == P_HOME ? (cfg.waitSec > 15 ? cfg.waitSec : 15) : cfg.waitSec;      // Home first shows its own layout without a PC
  if (!pcOn && !lossDone && t - pcLast > (uint32_t)quiet * 1000) {        // PC has gone quiet
    lossDone = true; if (cfg.autoSwitch && (page == P_HOME || page == P_SENSORS || page == P_CPU || page == P_GPU || page == P_RAM)) go(P_DESK);
  }
  if (page == P_HOME && cfg.autoSwitch && t - lastTouch > 15000) go(pcOn ? P_SENSORS : P_DESK);
  if ((page == P_WIFI_ADD && joinState == 2) || (page == P_LOC_ADD && cityState == 2)) { static uint32_t okAt = 0; if (!okAt || t - okAt > 60000) okAt = t; if (t - okAt > 3500) { okAt = 0; bool w = page == P_WIFI_ADD; if (w && !cfg.places) { cityState = 1; go(P_LOC_GUESS); hookCityDetect(); } else go(w ? P_WIFI : P_LOC); } }
  if (t - histAt >= 2000) { histAt = t;
    if (pcOn || histN) { if (histN == HIST_N) { for (int k = 0; k < 6; k++) memmove(hist[k], hist[k] + 1, (HIST_N - 1) * sizeof(int16_t)); histN--; }
      int v[6] = { pc.ct, pc.cp, pc.cu, pc.gt, pc.gp, pc.gu }; for (int k = 0; k < 6; k++) hist[k][histN] = (int16_t)(pcOn ? v[k] : NA); histN++; } }
  float hT = pcOn ? 0.f : 1.f;                                                  // Home layout: 0.6 s from one to the other
  if (page != P_HOME) homeP = hT; else if (!uiFade) homeP = hT > homeP ? fminf(hT, homeP + dt / .6f) : fmaxf(hT, homeP - dt / .6f);
  bool moving = page == P_HOME && homeP != hT;
  if (pcOn && pc.cp != NA && pc.gp != NA) { float w = (pc.cp + pc.gp + 50) / .88f; if (aPw < 0) aPw = w; else aPw += (w - aPw) * (1 - expf(-dt * 1.5f)); } else aPw = -1;   // CPU + GPU + about 50 W for the rest, power supply about 88% efficient
  float k = uiFade || (page == P_HOME && homeP > .22f) ? 0 : 1 - expf(-dt * 7);    // meters start once they can be seen
  aCu += ((pcOn && pc.cu != NA ? pc.cu : 0) - aCu) * k; aGu += ((pcOn && pc.gu != NA ? pc.gu : 0) - aGu) * k; aRu += ((pcOn && pc.ru != NA && pc.rt > 0 ? 100.f * pc.ru / pc.rt : 0) - aRu) * k;
  if (clk.ok && clk.m != lastMin) { lastMin = clk.m; dirty = true; }
  bool live = page == P_HOME || page == P_SENSORS || page == P_CPU || page == P_GPU || page == P_RAM || page == P_WIFI_ADD || page == P_LOC_ADD || page == P_LOC_GUESS || (page == P_UPDATE && (upState == U_CHECK || upState == U_LOAD));
  uint32_t gap = moving || (live && t - enterAt < 900) ? 16 : live ? 45 : 500;   // more frames while something is sweeping
  if (uiFade && !pageChanged) return false;                                      // keep the picture still while the light comes up
  if (!dirty && t - lastDraw < gap) return false;
  dirty = false; lastDraw = t; return true;
}
