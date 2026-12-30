// Copyright (c) 2026 Hanish Singh. SPDX-License-Identifier: MIT
/* ============================================================================
   HS-X1 (Desk Deck)          by Hanish Singh
   ESP32 + 2.8" ILI9341 (240x320) + XPT2046 resistive touch

   Files in this folder:
     DeskDeck.ino  hardware, Wi-Fi, weather and the link to the PC (this file)
     ui.h          every screen, the touch buttons and the auto switch
     update.h      software update over Wi-Fi
     version.h     the version number and the note for each release
     sha256.h      checks that an update arrived undamaged
     fonts.h       smooth fonts (auto-generated)

   GitHub builds this for you after every change. The build settings (board, memory
   layout, library versions) are in .github/workflows/build.yml.

   There is no Wi-Fi name, password or city to edit. You set them on the deck.
   ============================================================================ */
#include <Arduino.h>
#include <SPI.h>
#include <LovyanGFX.hpp>
#include <XPT2046_Touchscreen.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>
#include "ui.h"

// ------------------------------------------------------------------ YOUR WIRING
// The only part to change if you wire the screen differently.
#define PIN_SCLK   18
#define PIN_MOSI   23
#define PIN_MISO   19
#define PIN_TFT_CS 15
#define PIN_TFT_DC  2
#define PIN_TFT_RST 4
#define PIN_TFT_BL 32
#define PIN_T_CS   27
#define PIN_T_IRQ  33
#define SCREEN_ROTATION 1        // picture upside down? use 3, then calibrate touch
#define SCREEN_INVERT false      // colours look like a photo negative? use true

// ------------------------------------------------------------------ LINK TO THE PC
#define LINK_BAUD 115200
#define TCP_PORT  8765
#define UDP_PORT  8766

SET_LOOP_TASK_STACK_SIZE(12 * 1024);

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel;
  lgfx::Bus_SPI _bus;
 public:
  LGFX() {
    auto b = _bus.config();
    b.spi_host = SPI3_HOST; b.spi_mode = 0; b.freq_write = 40000000; b.freq_read = 16000000;
    b.pin_sclk = PIN_SCLK; b.pin_mosi = PIN_MOSI; b.pin_miso = PIN_MISO; b.pin_dc = PIN_TFT_DC;
    _bus.config(b); _panel.setBus(&_bus);
    auto p = _panel.config();
    p.pin_cs = PIN_TFT_CS; p.pin_rst = PIN_TFT_RST; p.panel_width = 240; p.panel_height = 320;
    p.offset_rotation = 1; p.invert = SCREEN_INVERT; p.bus_shared = true;
    _panel.config(p); setPanel(&_panel);
  }
};
static LGFX lcd;
static XPT2046_Touchscreen ts(PIN_T_CS, PIN_T_IRQ);
static Preferences prefs;

// ------------------------------------------------------------------ PAIRED PCs
struct Pc { char id[20]; char key[20]; };
#define MAX_PCS 4
static Pc pcs[MAX_PCS];
static char deckId[8];

// ------------------------------------------------------------------ JOBS FOR THE NETWORK TASK
static volatile bool jobPortalOn = false, jobPortalOff = false, jobDetect = false, jobWeather = false, jobDrop = false, jobJoin = false, jobScan = false;
static volatile uint32_t saveAt = 0;
static volatile int lastReason = 0;
static char joinSsid[33], joinPass[65];
static bool joinFromPhone = false;
static bool portalUp = false, cityPage = false, webUp = false;
static char cityToken[12];
static String scanJson = "[]";
static int32_t tzOff = 0; static volatile bool tzKnown = false;

static void defaults() {
  memset(&cfg, 0, sizeof(cfg)); cfg.magic = 0xDD010001;
  cfg.autoBright = 1; cfg.dayLevel = 80; cfg.nightLevel = 10; cfg.autoSwitch = 1; cfg.waitSec = 10; cfg.nightOn = 1; cfg.nightStart = 23; cfg.nightEnd = 7;
  cfg.cx0 = 452; cfg.cx1 = 3670; cfg.cy0 = 3784; cfg.cy1 = 455;
}
static void loadAll() {
  prefs.begin("deskdeck", false); defaults();
  static Settings s;
  if (prefs.getBytesLength("cfg") == sizeof(s) && prefs.getBytes("cfg", &s, sizeof(s)) == sizeof(s) && s.magic == cfg.magic) cfg = s;
  if (cfg.nets > MAX_NETS || cfg.places > MAX_PLACES || cfg.theme > 2) defaults();
  memset(pcs, 0, sizeof(pcs)); if (prefs.getBytesLength("pcs") == sizeof(pcs)) prefs.getBytes("pcs", pcs, sizeof(pcs));
  tzKnown = prefs.isKey("tz"); if (tzKnown) tzOff = prefs.getInt("tz", 0);
  th = &THEMES[cfg.theme];
}
static void saveAll() { prefs.putBytes("cfg", &cfg, sizeof(cfg)); prefs.putBytes("pcs", pcs, sizeof(pcs)); }
static void setTz(int32_t o) { if (tzKnown && o == tzOff) return; tzOff = o; tzKnown = true; prefs.putInt("tz", o); }
static void randHex(char* out, int n) { for (int i = 0; i < n; i++) out[i] = "0123456789abcdef"[esp_random() & 15]; out[n] = 0; }

// ------------------------------------------------------------------ BUTTON JOBS (called by ui.h)
void hookSave() { uint32_t t = millis() + 500; saveAt = t ? t : 1; }
void hookWifiPortal(bool on) { qrText[0] = 0; if (on) { jobPortalOff = false; jobPortalOn = true; } else { jobPortalOn = false; jobPortalOff = true; } }
void hookWifiJoin(int i) { if (i < 0 || i >= cfg.nets) return; strcpy(joinSsid, cfg.net[i].ssid); strcpy(joinPass, cfg.net[i].pass); joinFromPhone = false; jobJoin = true; }
void hookWifiForget(int i) {
  if (i < 0 || i >= cfg.nets) return;
  if (wifiUp && !strcmp(cfg.net[i].ssid, wifiName)) jobDrop = true;
  for (int k = i; k + 1 < cfg.nets; k++) cfg.net[k] = cfg.net[k + 1];
  cfg.nets--; memset(&cfg.net[cfg.nets], 0, sizeof(Net)); hookSave();
}
void hookCityPortal(bool on) {
  qrText[0] = 0; cityPage = on; if (!on) return;
  cityState = 0; if (wifiUp) { randHex(cityToken, 8); snprintf(qrText, sizeof(qrText), "http://%s/city?k=%s", WiFi.localIP().toString().c_str(), cityToken); }
}
void hookCityDetect() { cityState = 1; jobDetect = true; }
void hookWeatherNow() { jobWeather = true; }
void hookRestart() { saveAll(); delay(50); ESP.restart(); }
void hookFactoryReset() { prefs.clear(); delay(50); ESP.restart(); }

// ------------------------------------------------------------------ PHONE PAGES
static const char CSS[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Desk Deck</title><style>
*{box-sizing:border-box}body{margin:0;background:#05090d;color:#eaf2f7;font:17px system-ui,sans-serif;padding:22px;max-width:480px;margin:auto}h1{font-size:26px;margin:6px 0 2px}p{color:#93a4b2;margin:4px 0 18px}
.r{border:1.5px solid #00bed6;border-radius:14px;background:#0b141b;padding:15px;margin:9px 0;display:flex;justify-content:space-between;gap:10px;cursor:pointer}.r small{color:#93a4b2}
input{width:100%;font-size:18px;padding:14px;border-radius:12px;border:1.5px solid #2b3a46;background:#0b141b;color:#fff;margin:8px 0}button{width:100%;font-size:18px;font-weight:700;padding:15px;border:0;border-radius:12px;background:#00bed6;color:#04252b;margin:8px 0}
.g{background:#1c2a35;color:#eaf2f7}label{display:block;padding:8px 0}label input{width:auto;margin-right:8px}#m{min-height:26px;font-weight:600;color:#ffcc46}</style></head><body>)HTML";
static const char WIFI_PAGE[] PROGMEM = R"HTML(<h1>Desk Deck Wi-Fi</h1><p>Pick your network. Only 2.4 GHz networks are shown.</p><div id="m">Loading networks...</div><div id="l"></div>
<div id="f" style="display:none"><h1 id="n"></h1><input id="p" type="password" placeholder="Wi-Fi password" autocomplete="off" autocapitalize="none"><label><input type="checkbox" id="s">Show password</label><button id="j">Connect</button><button class="g" id="b">Back to the list</button></div>
<button class="g" id="a">Scan again</button><script>
var $=function(i){return document.getElementById(i)},S='',T=0;
function list(again){$('m').textContent='Looking for networks...';fetch('/scan'+(again?'?again=1':'')).then(function(r){return r.json()}).then(function(d){if(d.busy){setTimeout(list,1500);return}
$('l').innerHTML='';$('m').textContent=d.n.length?'':'No networks found. Try again.';d.n.forEach(function(w){var e=document.createElement('div');e.className='r';var t=document.createElement('span');t.textContent=w.s;var q=document.createElement('small');q.textContent=(w.r>-60?'Strong':w.r>-72?'Good':'Weak')+(w.o?', open':'');e.append(t,q);e.onclick=function(){S=w.s;$('n').textContent=S;$('p').value='';$('p').style.display=w.o?'none':'';$('l').style.display=$('a').style.display='none';$('f').style.display='';$('m').textContent=''};$('l').append(e)})}).catch(function(){setTimeout(list,2000)})}
$('s').onchange=function(){$('p').type=this.checked?'text':'password'};$('b').onclick=function(){$('f').style.display='none';$('l').style.display=$('a').style.display=''};$('a').onclick=function(){list(1)};
$('j').onclick=function(){$('m').textContent='Connecting. This can take 20 seconds...';fetch('/join',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'s='+encodeURIComponent(S)+'&p='+encodeURIComponent($('p').value)}).then(function(){clearInterval(T);T=setInterval(chk,1500)})};
function chk(){fetch('/state').then(function(r){return r.json()}).then(function(d){if(d.j==1)return;clearInterval(T);$('m').textContent=d.j==2?'Connected! You can close this page.':d.j==3?'Wrong password. Please try again.':'Could not connect. Move closer or try again.';if(d.j==2)$('f').style.display='none'}).catch(function(){$('m').textContent='Please check the result on the deck.'})}
list();</script></body></html>)HTML";
static const char CITY_PAGE[] PROGMEM = R"HTML(<h1>Your city</h1><p>Type at least three letters, then tap your city.</p><input id="q" placeholder="For example: Bareilly" autocomplete="off"><div id="m"></div><div id="l"></div><script>
var $=function(i){return document.getElementById(i)},K=new URLSearchParams(location.search).get('k'),t=0;
$('q').oninput=function(){clearTimeout(t);t=setTimeout(go,350)};
function go(){var q=$('q').value.trim();if(q.length<3){$('l').innerHTML='';return}fetch('https://geocoding-api.open-meteo.com/v1/search?count=8&language=en&name='+encodeURIComponent(q)).then(function(r){return r.json()}).then(function(d){$('l').innerHTML='';var a=d.results||[];$('m').textContent=a.length?'':'Nothing found. Check the spelling.';
a.forEach(function(c){var g=[c.admin1,c.country].filter(Boolean).join(', '),e=document.createElement('div');e.className='r';var s=document.createElement('span');s.textContent=c.name;var h=document.createElement('small');h.textContent=g;e.append(s,h);e.onclick=function(){fetch('/setcity',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'k='+K+'&n='+encodeURIComponent(c.name)+'&g='+encodeURIComponent(g)+'&a='+c.latitude+'&o='+c.longitude}).then(function(r){$('l').innerHTML='';$('m').textContent=r.ok?c.name+' saved. You can close this page.':'This page has expired. Scan the QR code again.'})};$('l').append(e)})}).catch(function(){$('m').textContent='No internet on this phone.'})}
</script></body></html>)HTML";

static WebServer web(80);
static DNSServer dns;
static bool onPortal() { return portalUp && web.client().localIP() == WiFi.softAPIP(); }
static void sendPage(const char* body) { String s = FPSTR(CSS); s += FPSTR(body); web.sendHeader("Cache-Control", "no-store"); web.send(200, "text/html; charset=utf-8", s); }
static void copyUtf8(char* d, size_t cap, const String& s) {          // copies text without cutting a letter in half
  size_t n = s.length(); if (n > cap - 1) { n = cap - 1; while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--; } memcpy(d, s.c_str(), n); d[n] = 0;
}
static void webSetup() {
  web.on("/", HTTP_GET, []() { if (onPortal()) sendPage(WIFI_PAGE); else web.send(404, "text/plain", "Open Settings on your Desk Deck."); });
  web.on("/scan", HTTP_GET, []() { if (!onPortal()) { web.send(403, "text/plain", ""); return; } if (web.hasArg("again")) jobScan = true; web.send(200, "application/json", jobScan ? String("{\"busy\":1}") : "{\"n\":" + scanJson + "}"); });
  web.on("/join", HTTP_POST, []() {
    if (!onPortal()) { web.send(403, "text/plain", ""); return; }
    String s = web.arg("s"), p = web.arg("p"); if (!s.length() || s.length() > 32 || p.length() > 64) { web.send(400, "text/plain", ""); return; }
    strcpy(joinSsid, s.c_str()); strcpy(joinPass, p.c_str()); joinFromPhone = true; joinState = 1; jobJoin = true; web.send(200, "text/plain", "ok"); });
  web.on("/state", HTTP_GET, []() { char b[24]; snprintf(b, sizeof(b), "{\"j\":%d}", (int)joinState); web.send(200, "application/json", b); });
  web.on("/city", HTTP_GET, []() { if (cityPage && web.arg("k") == cityToken) sendPage(CITY_PAGE); else web.send(403, "text/plain", "This page has expired. Scan the QR code on the deck again."); });
  web.on("/setcity", HTTP_POST, []() {
    if (!cityPage || web.arg("k") != cityToken || !web.arg("n").length()) { web.send(403, "text/plain", ""); return; }
    Place p; memset(&p, 0, sizeof(p)); copyUtf8(p.name, sizeof(p.name), web.arg("n")); copyUtf8(p.region, sizeof(p.region), web.arg("g")); p.lat = web.arg("a").toFloat(); p.lon = web.arg("o").toFloat();
    addPlace(p); cityState = 2; web.send(200, "text/plain", "ok"); });
  web.onNotFound([]() { if (onPortal()) { web.sendHeader("Location", "http://192.168.4.1/"); web.send(302, "text/plain", ""); } else web.send(404, "text/plain", ""); });
}

// ------------------------------------------------------------------ NETWORK TASK (runs on core 0, so the screen never freezes)
static void doScan() {
  int n = WiFi.scanNetworks(); JsonDocument d; JsonArray a = d.to<JsonArray>();
  for (int i = 0; i < n && a.size() < 15; i++) {
    String s = WiFi.SSID(i); if (!s.length()) continue;
    bool dup = false; for (JsonObject o : a) if (s == (const char*)(o["s"] | "")) dup = true;
    if (dup) continue;
    JsonObject o = a.add<JsonObject>(); o["s"] = s; o["r"] = WiFi.RSSI(i); o["o"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete(); String out; serializeJson(d, out); scanJson = out;
}
static void portalStart() {
  doScan(); if (jobPortalOff) return;
  char ap[24], pw[12]; snprintf(ap, sizeof(ap), "DeskDeck-%s", deckId); randHex(pw, 10);
  WiFi.mode(WIFI_AP_STA); WiFi.softAP(ap, pw); delay(150);
  dns.start(53, "*", WiFi.softAPIP()); portalUp = true; snprintf(qrText, sizeof(qrText), "WIFI:T:WPA;S:%s;P:%s;;", ap, pw);
}
static void portalStop() { if (!portalUp) return; portalUp = false; dns.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); }
static void rememberNet() {
  int k = -1; for (int i = 0; i < cfg.nets; i++) if (!strcmp(cfg.net[i].ssid, joinSsid)) k = i;
  if (k < 0) { if (cfg.nets == MAX_NETS) { for (int i = 0; i + 1 < MAX_NETS; i++) cfg.net[i] = cfg.net[i + 1]; cfg.nets--; } k = cfg.nets; memset(&cfg.net[k], 0, sizeof(Net)); strcpy(cfg.net[k].ssid, joinSsid); cfg.nets++; }
  strcpy(cfg.net[k].pass, joinPass); hookSave();
}
static bool getJson(const String& url, JsonDocument& d) {
  HTTPClient http; http.setConnectTimeout(8000); http.setTimeout(8000); bool ok = false; int code;
  if (url.startsWith("https")) {
    WiFiClientSecure c; c.setInsecure();                         // public weather data only, nothing private is sent
    if (http.begin(c, url)) { code = http.GET(); if (code == 200) { String s = http.getString(); ok = !deserializeJson(d, s); } http.end(); }
  } else { WiFiClient c; if (http.begin(c, url)) { code = http.GET(); if (code == 200) { String s = http.getString(); ok = !deserializeJson(d, s); } http.end(); } }
  return ok;
}
#include "update.h"
static int rnd(float f) { return (int)lroundf(f); }
static int weekday(int y, int m, int d) { static const int t[] = { 0,3,2,5,0,3,5,1,4,6,2,4 }; if (m < 3) y--; return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7; }
static bool fetchWeather() {
  if (!cfg.places) { wx.ok = false; return true; }
  Place p = cfg.pl[cfg.place]; JsonDocument d;
  String u = "https://api.open-meteo.com/v1/forecast?latitude=" + String(p.lat, 4) + "&longitude=" + String(p.lon, 4) +
    "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code,is_day&hourly=temperature_2m&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=4&forecast_hours=25";
  if (!getJson(u, d) || d["current"].isNull()) return false;
  if (strcmp(p.name, cfg.pl[cfg.place].name)) { jobWeather = true; return true; }      // city changed meanwhile
  JsonObject c = d["current"]; Wx w; memset(&w, 0, sizeof(w));
  w.temp = rnd(c["temperature_2m"] | 0.f); w.hum = rnd(c["relative_humidity_2m"] | 0.f); w.wind = rnd(c["wind_speed_10m"] | 0.f); w.code = c["weather_code"] | 0; w.day = c["is_day"] | 1;
  JsonArray h = d["hourly"]["temperature_2m"]; const char* h0 = d["hourly"]["time"][0] | ""; if (strlen(h0) >= 13) w.hour0 = atoi(h0 + 11);
  for (float v : h) { if (w.hours >= 25) break; w.hourly[w.hours++] = (int8_t)rnd(v); }
  for (int i = 0; i < 3; i++) {
    const char* t = d["daily"]["time"][i + 1] | ""; int y, m, q; if (sscanf(t, "%d-%d-%d", &y, &m, &q) != 3) break;
    w.dMin[i] = rnd(d["daily"]["temperature_2m_min"][i + 1] | 0.f); w.dMax[i] = rnd(d["daily"]["temperature_2m_max"][i + 1] | 0.f); w.dCode[i] = d["daily"]["weather_code"][i + 1] | 0; w.dDay[i] = weekday(y, m, q); w.dNum[i] = q; w.days = i + 1;
  }
  w.ok = true; wx = w; setTz(d["utc_offset_seconds"] | 0); dirty = true; return true;
}
static bool fetchCity(bool ask) {
  JsonDocument d; if (!getJson("http://ip-api.com/json/?fields=status,city,regionName,country,lat,lon,offset", d) || strcmp(d["status"] | "", "success")) return false;
  if (!cfg.places) setTz(d["offset"] | 0);
  if (ask) { memset(&guess, 0, sizeof(guess)); copyUtf8(guess.name, sizeof(guess.name), String((const char*)(d["city"] | "")));
    String g = String((const char*)(d["regionName"] | "")) + ", " + String((const char*)(d["country"] | "")); copyUtf8(guess.region, sizeof(guess.region), g); guess.lat = d["lat"] | 0.f; guess.lon = d["lon"] | 0.f; if (!guess.name[0]) return false; }
  return true;
}
static void netTask(void*) {
  WiFi.persistent(false); WiFi.setHostname("deskdeck"); WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(false); WiFi.setSleep(false);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t i) { lastReason = i.wifi_sta_disconnected.reason; }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  webSetup();
  bool trying = false, joining = false, was = false; uint32_t tryAt = 0, nextTry = 0, nextWx = 0, nextTz = 0, sec = 0;
  for (;;) {
    uint32_t t = millis();
    if (saveAt && (int32_t)(t - saveAt) >= 0) { saveAt = 0; saveAll(); }
    if (jobPortalOff) { jobPortalOff = false; portalStop(); }
    if (jobPortalOn) { jobPortalOn = false; if (trying) { WiFi.disconnect(); trying = false; } portalStart(); }
    if (jobScan && portalUp) { doScan(); jobScan = false; }
    if (jobDrop) { jobDrop = false; WiFi.disconnect(); nextTry = t + 1500; }
    if (jobJoin) { jobJoin = false; lastReason = 0; WiFi.disconnect(); delay(200); lastReason = 0; if (joinPass[0]) WiFi.begin(joinSsid, joinPass); else WiFi.begin(joinSsid); trying = joining = true; tryAt = millis(); t = tryAt; }

    bool up = WiFi.status() == WL_CONNECTED;
    if (up && trying && t - tryAt > 600 && (!joining || WiFi.SSID() == joinSsid)) { trying = false; if (joining) { joining = false; rememberNet(); if (joinFromPhone) joinState = 2; } }
    if (trying) {
      int r = lastReason; bool badPass = r == 2 || r == 15 || r == 202 || r == 204, over = t - tryAt > 20000;
      if (over || (joining && badPass && t - tryAt > 6000)) { WiFi.disconnect(); trying = false; if (joining && joinFromPhone) joinState = badPass ? 3 : 4; joining = false; nextTry = t + 8000; }
      else if (lastReason && t - tryAt > 2500 && !badPass) { static uint32_t again = 0; if (t - again > 4000) { again = t; WiFi.reconnect(); } }
    }
    if (!up && !trying && !portalUp && cfg.nets && (int32_t)(t - nextTry) >= 0) {        // join the strongest saved network
      int n = WiFi.scanNetworks(), best = -1, br = -999;
      for (int i = 0; i < n; i++) for (int k = 0; k < cfg.nets; k++) if (WiFi.SSID(i) == cfg.net[k].ssid && WiFi.RSSI(i) > br) { br = WiFi.RSSI(i); best = k; }
      WiFi.scanDelete(); nextTry = millis() + 15000;
      if (best >= 0) { lastReason = 0; if (cfg.net[best].pass[0]) WiFi.begin(cfg.net[best].ssid, cfg.net[best].pass); else WiFi.begin(cfg.net[best].ssid); trying = true; tryAt = millis(); }
    }
    if (up != was) { was = up; dirty = true; if (up) { configTime(0, 0, "pool.ntp.org", "time.google.com"); nextWx = 0; nextTz = 0; if (!webUp) { webUp = true; web.begin(); } } else nextTry = t + 1000; }
    if (portalUp && !webUp) { webUp = true; web.begin(); }
    if (up && t - sec > 1000) { sec = t; wifiRssi = WiFi.RSSI(); String s = WiFi.SSID(); strncpy(wifiName, s.c_str(), 32); }
    if (up && !wifiName[0]) { String s = WiFi.SSID(); strncpy(wifiName, s.c_str(), 32); }
    if (!up) wifiName[0] = 0;
    wifiUp = up;

    if (portalUp) dns.processNextRequest();
    if (webUp) web.handleClient();

    if (jobDetect) { jobDetect = false; cityState = up && fetchCity(true) ? 2 : 3; dirty = true; }
    if (jobWeather) { jobWeather = false; nextWx = 0; }
    if (up && !portalUp && (!nextWx || (int32_t)(t - nextWx) >= 0)) { bool ok = fetchWeather(); nextWx = millis() + (ok ? 15UL : 1UL) * 60000UL; if (!nextWx) nextWx = 1; }
    if (up && !portalUp && !cfg.places && !tzKnown && (!nextTz || (int32_t)(t - nextTz) >= 0)) { fetchCity(false); nextTz = millis() + 60000; }
    updateLoop(up && !portalUp);
    vTaskDelay(pdMS_TO_TICKS(portalUp ? 4 : 12));
  }
}

// ------------------------------------------------------------------ LINK TO THE PC (USB first, Wi-Fi second)
static WiFiServer tcpSrv(TCP_PORT); static WiFiClient pcLink; static WiFiUDP udpSrv;
static bool netReady = false, wAuth = false; static char wId[20] = ""; static uint32_t wLast = 0, usbLast = 0, lockUntil = 0; static int tries = 0, infoFrom = -1;
static char rxU[1500], rxW[1500]; static int rnU = 0, rnW = 0;
enum { VIA_USB, VIA_WIFI };

static void reply(int via, const char* s) { if (via == VIA_USB) Serial.println(s); else if (pcLink && pcLink.connected()) { pcLink.print(s); pcLink.print("\n"); } }
static const char* keyFor(const char* id, bool make) {
  int freeSlot = -1; for (int i = 0; i < MAX_PCS; i++) { if (pcs[i].id[0] && !strcmp(pcs[i].id, id)) return pcs[i].key; if (!pcs[i].id[0] && freeSlot < 0) freeSlot = i; }
  if (!make || !id[0]) return "";
  if (freeSlot < 0) { for (int i = 0; i + 1 < MAX_PCS; i++) pcs[i] = pcs[i + 1]; freeSlot = MAX_PCS - 1; }      // forget the oldest PC
  strncpy(pcs[freeSlot].id, id, 19); pcs[freeSlot].id[19] = 0; randHex(pcs[freeSlot].key, 16); hookSave(); return pcs[freeSlot].key;
}
static void welcome(int via, const char* id) { char b[96]; snprintf(b, sizeof(b), "{\"t\":\"deskdeck\",\"id\":\"%s\",\"v\":1,\"key\":\"%s\"}", deckId, keyFor(id, true)); reply(via, b); }
void hookPairCancel() { pairCode[0] = 0; lockUntil = millis() + 60000; if (pcLink) pcLink.stop(); wAuth = false; }
static void copyStr(char* d, size_t cap, const char* s) { strncpy(d, s ? s : "", cap - 1); d[cap - 1] = 0; }
static void handleLine(int via, char* line) {
  if (line[0] != '{') return;
  JsonDocument d; if (deserializeJson(d, (const char*)line)) return;
  const char* t = d["t"] | "";
  if (!strcmp(t, "who")) {
    const char* id = d["pc"] | ""; const char* key = d["key"] | "";
    if (via == VIA_USB) { usbLast = millis(); welcome(via, id); return; }
    const char* k = keyFor(id, false); copyStr(wId, sizeof(wId), id);
    if (k[0] && !strcmp(k, key)) { wAuth = true; welcome(via, id); return; }
    if ((int32_t)(millis() - lockUntil) < 0) { reply(via, "{\"t\":\"locked\"}"); return; }
    snprintf(pairCode, sizeof(pairCode), "%04u", (unsigned)(esp_random() % 10000)); copyStr(pairName, sizeof(pairName), d["name"] | "A PC"); tries = 0; go(P_PAIR); wakeUntil = now_ + 60000; reply(via, "{\"t\":\"pair\"}"); return;
  }
  if (!strcmp(t, "code") && via == VIA_WIFI) {
    if (pairCode[0] && !strcmp(pairCode, d["c"] | "")) { pairCode[0] = 0; wAuth = true; welcome(via, wId); if (page == P_PAIR) go(pageBefore); }
    else if (++tries >= 5) { reply(via, "{\"t\":\"locked\"}"); hookPairCancel(); if (page == P_PAIR) go(pageBefore); }
    else reply(via, "{\"t\":\"bad\"}");
    return;
  }
  if (via == VIA_WIFI && !wAuth) return;
  if (via == VIA_USB) usbLast = millis(); else { wLast = millis(); if (usbLast && millis() - usbLast < 5000) return; }      // USB wins
  if (!strcmp(t, "hello")) {
    char old[40]; strcpy(old, pc.cpu); char oldPc[24]; strcpy(oldPc, pc.pc); copyStr(pc.pc, sizeof(pc.pc), d["pc"] | ""); copyStr(pc.cpu, sizeof(pc.cpu), d["cpu"] | ""); copyStr(pc.gpu, sizeof(pc.gpu), d["gpu"] | ""); copyStr(pc.ram, sizeof(pc.ram), d["ram"] | "");
    pc.cpk = d["cpk"] | 90; pc.gpk = d["gpk"] | 150; infoFrom = via; if (strcmp(old, pc.cpu) || strcmp(oldPc, pc.pc)) uiNewPc(); dirty = true; return;
  }
  if (!strcmp(t, "time")) {
    long u = d["u"] | 0L; if (u > 1700000000L && (!wifiUp || time(nullptr) < 1700000000)) { struct timeval tv; tv.tv_sec = u; tv.tv_usec = 0; settimeofday(&tv, nullptr); }
    if (!cfg.places && d["o"].is<int>()) setTz(d["o"].as<int>()); return;
  }
  if (infoFrom != via) { static uint32_t asked = 0; if (millis() - asked > 1500) { asked = millis(); reply(via, "{\"t\":\"need\"}"); } return; }
  if (!strcmp(t, "s")) {
    #define G(f, k) pc.f = d[k].is<float>() ? rnd(d[k].as<float>()) : NA
    G(cu, "cu"); G(ct, "ct"); G(cc, "cc"); G(cp, "cp"); G(cf, "cf"); G(gu, "gu"); G(gt, "gt"); G(gc, "gc"); G(gp, "gp"); G(gf, "gf"); G(gh, "gh"); G(gm, "gm"); G(gmc, "gmc"); G(ru, "ru"); G(rt, "rt"); G(fps, "fps");
    pc.vu = d["vu"].is<float>() ? rnd(d["vu"].as<float>()) : NA; pc.vt = d["vt"].is<float>() ? rnd(d["vt"].as<float>()) : NA;
    #undef G
    if (pc.cu != NA) pc.cu = clampi(pc.cu, 0, 100);
    if (pc.gu != NA) pc.gu = clampi(pc.gu, 0, 100);
    if (d["cpk"].is<int>()) pc.cpk = d["cpk"];
    if (d["gpk"].is<int>()) pc.gpk = d["gpk"];
    JsonArray c = d["co"]; int n = 0; for (int v : c) { if (n >= MAX_CORES) break; pc.core[n++] = (uint8_t)clampi(v, 0, 100); } pc.cores = n;
    pcOld = (d["old"] | 0) >= 3; uiPcSample(); return;
  }
  if (!strcmp(t, "x")) {
    int n = 0; for (JsonArray a : d["app"].as<JsonArray>()) { if (n >= 3) break; copyStr(pc.app[n], sizeof(pc.app[n]), a[0] | ""); pc.appMB[n] = a[1] | 0; n++; } pc.apps = n;
    n = 0; for (JsonArray a : d["drv"].as<JsonArray>()) { if (n >= 6) break; copyStr(pc.drv[n], sizeof(pc.drv[n]), a[0] | ""); pc.drvU[n] = a[1] | 0; pc.drvT[n] = a[2] | 0; n++; } pc.drives = n;
  }
}
static void feed(int via, char* buf, int& n, int cap, int c) {
  if (c == '\n') { if (n > 0 && n < cap) { buf[n] = 0; handleLine(via, buf); } n = 0; } else if (c != '\r') { if (n < cap - 1) buf[n++] = (char)c; else n = cap; }      // too long: drop the line
}
static void linkLoop() {
  while (Serial.available()) feed(VIA_USB, rxU, rnU, sizeof(rxU), Serial.read());
  if (!wifiUp) { if (netReady && !wifiUp) { netReady = false; pcLink.stop(); wAuth = false; udpSrv.stop(); } return; }
  if (!netReady) { netReady = true; tcpSrv.begin(); tcpSrv.setNoDelay(true); udpSrv.begin(UDP_PORT); }
  if (udpSrv.parsePacket() > 0) {                                         // "is there a Desk Deck here?"
    char q[24]; int n = udpSrv.read(q, sizeof(q) - 1); q[n > 0 ? n : 0] = 0;
    if (!strncmp(q, "DESKDECK?", 9)) { char b[64]; int m = snprintf(b, sizeof(b), "{\"t\":\"deskdeck\",\"id\":\"%s\",\"port\":%d}", deckId, TCP_PORT); udpSrv.beginPacket(udpSrv.remoteIP(), udpSrv.remotePort()); udpSrv.write((const uint8_t*)b, m); udpSrv.endPacket(); }
  }
  if (pcLink && (!pcLink.connected() || millis() - wLast > (wAuth ? 12000UL : 120000UL))) { pcLink.stop(); wAuth = false; rnW = 0; if (page == P_PAIR) { pairCode[0] = 0; go(pageBefore); } }
  if (!pcLink || !pcLink.connected()) { WiFiClient c = tcpSrv.accept(); if (c) { pcLink = c; wAuth = false; rnW = 0; wLast = millis(); } }
  int guard = 4000; while (pcLink && pcLink.connected() && pcLink.available() && guard-- > 0) feed(VIA_WIFI, rxW, rnW, sizeof(rxW), pcLink.read());
}

// ------------------------------------------------------------------ SCREEN, LIGHT, TOUCH
#define BL_CH 0
static float blNow = 0;
static void blWrite(int duty) {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(PIN_TFT_BL, duty);
  #else
    ledcWrite(BL_CH, duty);
  #endif
}
static void blBegin() {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(PIN_TFT_BL, 5000, 8);
  #else
    ledcSetup(BL_CH, 5000, 8); ledcAttachPin(PIN_TFT_BL, BL_CH);
  #endif
  blWrite(0);
}
static int dutyFor(int pct) { float f = pct / 100.f; int d = (int)(powf(f, 1.8f) * 255 + .5f); return d < 2 ? 2 : d; }
static uint32_t bandHash[8];
static void drawScreen() {
  for (int i = 0; i < 8; i++) {
    drawBand(i);
    uint32_t h = 2166136261u; const uint32_t* w = (const uint32_t*)band; for (int k = 0; k < SCR_W * BAND_H / 2; k++) h = (h ^ w[k]) * 16777619u;
    if (h != bandHash[i]) { bandHash[i] = h; lcd.pushImage(0, i * BAND_H, SCR_W, BAND_H, band); }      // send only what changed
  }
}
static void updateClock() {
  time_t u = time(nullptr); bool ok = u > 1700000000 && tzKnown; if (ok != clk.ok) dirty = true; clk.ok = ok; if (!ok) return;
  u += tzOff; struct tm m; gmtime_r(&u, &m); clk.h = m.tm_hour; clk.m = m.tm_min; clk.s = m.tm_sec; clk.wday = m.tm_wday; clk.mday = m.tm_mday; clk.mon = m.tm_mon; clk.year = m.tm_year + 1900;
}

static void bootScreen() {                                              // start-up screen, drawn by drawBoot() in ui.h
  uint32_t t0 = millis(), t = 0;
  while ((t = millis() - t0) < BOOT_MS) {
    now_ = millis(); linkLoop();                                        // keep answering the PC while it plays
    for (int i = 0; i < 8; i++) { drawBoot(i, t); lcd.pushImage(0, i * BAND_H, SCR_W, BAND_H, band); }
    int target = dutyFor(uiBrightness());
    blNow += (target - blNow) * 0.35f; blWrite((int)(blNow + .5f));     // light fades in
    delay(1);
  }
  now_ = lastTouch = millis(); if (BOOT_MS > 0) pageChanged = true;     // quick fade into the normal screen
}

void setup() {
  blBegin();
  Serial.setRxBufferSize(4096); Serial.begin(LINK_BAUD);
  snprintf(deckId, sizeof(deckId), "%04X", (unsigned)((ESP.getEfuseMac() >> 32) & 0xFFFF));
  loadAll(); pcClear();
  lcd.init(); lcd.setRotation(SCREEN_ROTATION); lcd.setSwapBytes(true); lcd.fillScreen(0);
  SPI.begin(PIN_SCLK, PIN_MISO, PIN_MOSI, PIN_T_CS); ts.begin();
  now_ = millis(); page = cfg.autoSwitch ? P_DESK : P_HOME; lastTouch = now_;
  xTaskCreatePinnedToCore(netTask, "net", 16 * 1024, nullptr, 1, nullptr, 0);
  if (!cfg.nets) go(P_WIFI_ADD);                                       // first start: straight to the QR code
  bootScreen();                                                         // your name, then the normal screen
}

void loop() {
  now_ = millis(); updateClock(); linkLoop(); updateKeep();
  bool down = ts.touched(); int x = 0, y = 0; float rx = 0, ry = 0;
  if (down) {
    TS_Point p = ts.getPoint(); rx = p.y; ry = p.x;
    x = clampi((int)((rx - cfg.cx0) * 240.f / (cfg.cx1 - cfg.cx0)), 0, 239); y = clampi((int)((ry - cfg.cy0) * 320.f / (cfg.cy1 - cfg.cy0)), 0, 319);
  }
  uiTouch(down, x, y, rx, ry);
  bool draw = uiTick(now_); int target = dutyFor(uiBrightness());
  static uint32_t fadeAt = 0;                                           // one identical fade for every page
  if (pageChanged) { pageChanged = false; float b0 = blNow; for (int k = 5; k >= 0; k--) { blWrite((int)(b0 * k / 6)); delay(7); } blNow = b0 / 6; draw = uiFade = true; }
  if (draw) { drawScreen(); if (uiFade) fadeAt = millis(); }
  if (uiFade) {                                                         // light comes back in 0.15 s, by the clock and not by the page
    float f = (millis() - fadeAt) / 150.f; if (f >= 1) { f = 1; uiFade = false; }
    blNow = target * f * (2 - f);
  } else { blNow += (target - blNow) * 0.22f; if (fabsf(target - blNow) < 0.6f) blNow = target; }
  blWrite((int)(blNow + .5f));
  delay(uiFade ? 4 : draw ? 1 : 8);
}
