// Copyright (c) 2026 Hanish Singh. SPDX-License-Identifier: MIT
// ============================================================================
//  HS-X1 - update.h
//  Software update over Wi-Fi. Runs in the network task, so the screen keeps moving.
//  The new firmware goes into the spare half of the memory. The running copy is not touched.
// ============================================================================
#pragma once
#include <Update.h>
#include <esp_ota_ops.h>
#include "sha256.h"
#define UPDATE_URL "https://hanish94.github.io/hs-x1/"      // your GitHub page
#define SLOT_SIZE  1966080                                   // room for one copy of the firmware

static volatile bool jobUpCheck = false, jobUpGo = false;
static char upFile[40] = "", upSha[65] = "";

// A new version must run well for 20 seconds before it is accepted. If it crashes first, the old one returns.
extern "C" bool verifyRollbackLater() { return true; }
static void updateKeep() { static bool done = false; if (!done && millis() > 20000) { done = true; esp_ota_mark_app_valid_cancel_rollback(); } }

static void upSay(int state, const char* msg = "") { upMsg = msg; upState = state; dirty = true; }
void hookUpdateCheck() { if (upState == U_CHECK || upState == U_LOAD || upState == U_DONE) return; if (!wifiUp) { upSay(U_FAIL, "Wi-Fi is not connected"); return; } upSay(U_CHECK); jobUpCheck = true; }
void hookUpdateInstall() { if (upState != U_READY) return; if (!wifiUp) { upSay(U_FAIL, "Wi-Fi is not connected"); return; } upPct = 0; upSay(U_LOAD); jobUpGo = true; }

static bool upNewer(const char* a, const char* b) {            // is version a newer than b?
  int x[3] = { 0, 0, 0 }, y[3] = { 0, 0, 0 }; if (sscanf(a, "%d.%d.%d", x, x + 1, x + 2) != 3) return false; sscanf(b, "%d.%d.%d", y, y + 1, y + 2);
  for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i];
  return false;
}
static const char* upLook() {                                  // reads update.json; returns 0 when all is well
  if (time(nullptr) < 1700000000) return "The clock is not set yet";
  WiFiClientSecure c; c.useBuiltinCACertBundle();              // only the real GitHub is trusted
  HTTPClient http; http.setConnectTimeout(10000); http.setTimeout(10000);
  String u = String(UPDATE_URL) + "update.json?t=" + String((int)time(nullptr));
  if (!http.begin(c, u)) return "Could not reach GitHub";
  int code = http.GET(); if (code != 200) { http.end(); return "Could not reach GitHub"; }
  String s = http.getString(); http.end();
  JsonDocument d; if (deserializeJson(d, s)) return "The update page is not ready";
  const char *v = d["version"] | "", *f = d["file"] | "", *h = d["sha256"] | ""; int size = d["size"] | 0;
  if (!v[0] || strlen(v) >= sizeof(upNew) || !f[0] || strlen(f) >= sizeof(upFile) || strchr(f, '/') || strlen(h) != 64 || size < 100000 || size > SLOT_SIZE) return "The update page is not ready";
  strcpy(upNew, v); strcpy(upFile, f); strcpy(upSha, h); upSize = size; copyUtf8(upNote, sizeof(upNote), String((const char*)(d["note"] | "")));
  return 0;
}
static const char* upLoad() {                                  // downloads, checks and installs; returns 0 when all is well
  WiFiClientSecure c; c.useBuiltinCACertBundle();
  HTTPClient http; http.setConnectTimeout(10000); http.setTimeout(15000); http.useHTTP10(true);
  if (!http.begin(c, String(UPDATE_URL) + upFile)) return "Could not reach GitHub";
  int code = http.GET();
  if (code != 200 || http.getSize() != upSize) { http.end(); return code == 200 || code == 404 ? "Please check again" : "Could not reach GitHub"; }
  if (!Update.begin(upSize)) { http.end(); return "No room. Install once by USB"; }
  static uint8_t buf[2048]; Sha256 sha; sha.begin(); int done = 0; uint32_t last = millis(); const char* bad = 0; auto* s = http.getStreamPtr();
  while (done < upSize) {
    int n = s->available();
    if (n > 0) {
      if (n > (int)sizeof(buf)) n = sizeof(buf);
      if (n > upSize - done) n = upSize - done;
      n = s->read(buf, n);
      if (n > 0) { sha.add(buf, n); if (Update.write(buf, n) != (size_t)n) { bad = "Could not save the update"; break; } done += n; last = millis(); upPct = (int)((int64_t)done * 100 / upSize); }
    } else if (!s->connected() || millis() - last > 20000) { bad = "The download stopped"; break; }
    delay(1);
  }
  http.end(); char hex[65]; sha.hex(hex);
  if (!bad && strcmp(hex, upSha)) bad = "The download was damaged";
  if (bad) { Update.abort(); return bad; }
  return Update.end() ? 0 : "Could not save the update";
}
static void updateLoop(bool ready) {                           // called by the network task
  static uint32_t nextLook = 90000;                            // first quiet look 90 seconds after power-on, then once a day
  if (jobUpGo) {
    jobUpGo = false; const char* e = ready ? upLoad() : "Wi-Fi is not connected";
    if (e) upSay(U_FAIL, e); else { upSay(U_DONE); delay(2500); hookRestart(); }
    return;
  }
  bool asked = jobUpCheck; if (!asked && (!ready || upState == U_READY || (int32_t)(millis() - nextLook) < 0)) return;
  jobUpCheck = false; const char* e = ready ? upLook() : "Wi-Fi is not connected"; nextLook = millis() + (e ? 3600000UL : 86400000UL);
  asked = asked || jobUpCheck; jobUpCheck = false;             // tapped while the quiet look was running
  if (!e && upNewer(upNew, FW_VERSION)) upSay(U_READY); else if (asked) { if (e) upSay(U_FAIL, e); else upSay(U_LATEST); }
}
