/*
  RF HUB  —  ESP32 + CC1101 (433.92 MHz by default, other frequencies per button)
  ------------------------------------------------------------
  One web page on your phone that replaces your 433 MHz remotes.

  What it does
    * LEARN: listens for your original remotes and shows each code it hears
    * SAVE:  you name the code (device + function) and it is stored on the ESP32
    * SEND:  tap the button on the page and the ESP32 transmits that code
    * API:   simple URLs your own (Gemini-built) page can call

  Arduino IDE setup (see the guide for screenshots-level detail)
    Board package : "esp32" by Espressif Systems   -> Board: "ESP32 Dev Module"
    Libraries     : "rc-switch" by sui77
                    "SmartRC-CC1101-Driver-Lib" by LSatan
    (WiFi, WebServer, ESPmDNS and LittleFS come with the esp32 package.)

  Wiring (CC1101 pin -> ESP32 pin)   *** CC1101 is 3.3 V ONLY ***
    VCC  -> 3V3          GND  -> GND
    SCK  -> GPIO 18      MISO -> GPIO 19  (sometimes labeled SO / GDO1)
    MOSI -> GPIO 23  (SI)   CSN  -> GPIO 5  (CS / SS)
    GDO0 -> GPIO 26  (transmit data)
    GDO2 -> GPIO 27  (receive data)
  GDO0/GDO2 are on 26/27 instead of the library's example pins (2/4)
  because GPIO 2 is a boot pin and can make uploads fail.

  API (all GET, all return JSON, CORS open so any page on your LAN can call them)
    /api/status                     radio ok?, ip, button count
    /api/buttons                    every saved button
    /api/send?id=3                  transmit saved button #3
    /api/sendcode?code=..&bits=..&proto=..&pulse=..&repeat=..   transmit without saving
    /api/last                       last codes heard (newest first)
    /api/clearlast                  empty the "heard" list
    /api/save?device=..&name=..&code=..&bits=..&proto=..&pulse=..&repeat=..
    /api/delete?id=3                delete saved button #3
    /api/listen?on=1&freq=303.9     listening on at a frequency (restarts the radio) / ?on=0 off
    /api/scan                       hold a remote button: measures signal on common frequencies
  save / sendcode also take &freq=..  (MHz; default 433.92). Each saved button keeps its own.
  The CC1101 can tune 300-348, 387-464 and 779-928 MHz. This module's antenna is built for
  433 MHz, so other bands work at shorter range.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <RCSwitch.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>

// ===================== EDIT THESE =====================
const char* WIFI_SSID = "YOUR_WIFI_SSID";      // 2.4 GHz network only
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";
const char* HOSTNAME  = "rfhub";               // page will be http://rfhub.local
// ======================================================

const int   TX_PIN = 26;        // CC1101 GDO0
const int   RX_PIN = 27;        // CC1101 GDO2
const float FREQ_MHZ = 433.92;  // default frequency
const int   MIN_BITS = 12;      // ignore shorter decodes (usually noise)

const char* DB_FILE = "/buttons.txt";
const int   MAX_BUTTONS = 150;
const int   LAST_N = 12;

struct Button {
  String device;
  String name;
  unsigned long code;
  unsigned int bits;
  unsigned int proto;
  unsigned int pulse;
  unsigned int repeat;
  float freq;                   // MHz this button is sent on
};

struct Heard {
  unsigned long code;
  unsigned int bits, proto, pulse;
  float freq;
  unsigned long lastSeen;
  unsigned int count;
};

RCSwitch rf = RCSwitch();
WebServer server(80);

Button buttons[MAX_BUTTONS];
int buttonCount = 0;

Heard heard[LAST_N];
int heardCount = 0;

bool radioOk = false;
float rxFreq = FREQ_MHZ;        // frequency the receiver listens on
bool listening = true;          // receive on/off (toggled from the Learn tab)
int  rssiPeak = -200;           // strongest signal seen since the page last asked

// ---------------------------------------------------------------- helpers
String clean(String s) {                // strip characters that would break the file format
  s.replace("\t", " ");
  s.replace("\n", " ");
  s.replace("\r", " ");
  s.trim();
  if (s.length() > 40) s = s.substring(0, 40);
  return s;
}

String jsonStr(const String& s) {       // quote + escape a string for JSON
  String o = "\"";
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((uint8_t)c < 0x20) o += ' ';
    else o += c;
  }
  return o + "\"";
}

void cors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
}

void sendJson(int status, const String& body) {
  cors();
  server.send(status, "application/json", body);
}

void sendErr(const String& msg) {
  sendJson(400, "{\"ok\":false,\"error\":" + jsonStr(msg) + "}");
}

unsigned long argUL(const char* k, unsigned long def) {
  if (!server.hasArg(k) || server.arg(k).length() == 0) return def;
  return strtoul(server.arg(k).c_str(), nullptr, 10);
}

bool freqOk(float f) {                  // bands the CC1101 can tune
  return (f >= 300 && f <= 348) || (f >= 387 && f <= 464) || (f >= 779 && f <= 928);
}

float argFreq(float def) {
  if (!server.hasArg("freq") || server.arg("freq").length() == 0) return def;
  return server.arg("freq").toFloat();
}

// ---------------------------------------------------------------- storage
void saveAll() {
  File f = LittleFS.open(DB_FILE, "w");
  if (!f) return;
  for (int i = 0; i < buttonCount; i++) {
    Button& b = buttons[i];
    f.printf("%s\t%s\t%lu\t%u\t%u\t%u\t%u\t%.3f\n",
             b.device.c_str(), b.name.c_str(), b.code, b.bits, b.proto, b.pulse, b.repeat, b.freq);
  }
  f.close();
}

void loadAll() {
  buttonCount = 0;
  File f = LittleFS.open(DB_FILE, "r");
  if (!f) return;
  while (f.available() && buttonCount < MAX_BUTTONS) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;
    String part[8];
    int start = 0;
    for (int p = 0; p < 8; p++) {
      int tab = line.indexOf('\t', start);
      if (tab < 0) { part[p] = line.substring(start); start = line.length(); }
      else { part[p] = line.substring(start, tab); start = tab + 1; }
    }
    Button& b = buttons[buttonCount++];
    b.device = part[0];
    b.name   = part[1];
    b.code   = strtoul(part[2].c_str(), nullptr, 10);
    b.bits   = part[3].toInt();
    b.proto  = part[4].toInt();
    b.pulse  = part[5].toInt();
    b.repeat = part[6].toInt();
    b.freq   = part[7].toFloat();
    if (!freqOk(b.freq)) b.freq = FREQ_MHZ;   // buttons saved before frequencies existed
  }
  f.close();
}

// ---------------------------------------------------------------- radio
void startReceive() {
  if (!listening) { ELECHOUSE_cc1101.setSidle(); return; }
  ELECHOUSE_cc1101.SetRx(rxFreq);           // idle, tune to the listen frequency, receive
  rf.resetAvailable();
  rf.enableReceive(RX_PIN);
}

// Full restart of the radio: re-initialise the CC1101, retune, and re-arm the decoder.
// Turning listening ON from the page always does this, so it also "un-sticks" the receiver.
void radioRestart() {
  rf.disableReceive();
  ELECHOUSE_cc1101.Init();
  ELECHOUSE_cc1101.setMHZ(rxFreq);
  startReceive();
  rssiPeak = -200;
  if (listening) Serial.printf("Radio restarted: listening on %.3f MHz\n", rxFreq);
  else Serial.println("Radio restarted: idle");
}

void setListening(bool on) {
  listening = on;
  if (on) radioRestart();
  else { rf.disableReceive(); ELECHOUSE_cc1101.setSidle(); Serial.println("Listening off"); }
}

void transmit(unsigned long code, unsigned int bits, unsigned int proto,
              unsigned int pulse, unsigned int repeat, float freq) {
  rf.disableReceive();
  ELECHOUSE_cc1101.setSidle();
  ELECHOUSE_cc1101.setMHZ(freqOk(freq) ? freq : FREQ_MHZ);  // tune to this button's frequency
  ELECHOUSE_cc1101.setPA(12);                // reload the power table for this band (the library skips it below 323 MHz)
  ELECHOUSE_cc1101.SetTx();
  rf.enableTransmit(TX_PIN);
  rf.setProtocol(proto ? proto : 1);         // setProtocol resets pulse length...
  if (pulse) rf.setPulseLength(pulse);       // ...so set the learned pulse after it
  rf.setRepeatTransmit(repeat ? repeat : 10);
  rf.send(code, bits);
  rf.disableTransmit();
  pinMode(TX_PIN, INPUT);                    // let go of the GDO0 line while receiving
  startReceive();
}

void recordHeard(unsigned long code, unsigned int bits, unsigned int proto, unsigned int pulse) {
  // same code again? bump its count and move it to the top
  for (int i = 0; i < heardCount; i++) {
    if (heard[i].code == code && heard[i].bits == bits && heard[i].proto == proto && heard[i].freq == rxFreq) {
      Heard h = heard[i];
      h.count++;
      h.lastSeen = millis();
      h.pulse = pulse;
      for (int j = i; j > 0; j--) heard[j] = heard[j - 1];
      heard[0] = h;
      return;
    }
  }
  if (heardCount < LAST_N) heardCount++;
  for (int j = heardCount - 1; j > 0; j--) heard[j] = heard[j - 1];
  heard[0] = { code, bits, proto, pulse, rxFreq, millis(), 1 };
  Serial.printf("Heard: code=%lu bits=%u proto=%u pulse=%u freq=%.3f\n", code, bits, proto, pulse, rxFreq);
}

// ---------------------------------------------------------------- API handlers
String buttonJson(int i) {
  Button& b = buttons[i];
  return "{\"id\":" + String(i) +
         ",\"device\":" + jsonStr(b.device) +
         ",\"name\":" + jsonStr(b.name) +
         ",\"code\":" + String(b.code) +
         ",\"bits\":" + String(b.bits) +
         ",\"proto\":" + String(b.proto) +
         ",\"pulse\":" + String(b.pulse) +
         ",\"repeat\":" + String(b.repeat) +
         ",\"freq\":" + String(b.freq, 3) + "}";
}

void apiStatus() {
  int peak = rssiPeak;
  rssiPeak = -200;                           // each call reports the peak since the last call
  sendJson(200, "{\"ok\":true,\"radio\":" + String(radioOk ? "true" : "false") +
                ",\"listening\":" + String(listening ? "true" : "false") +
                ",\"rssi\":" + String(peak) +
                ",\"ip\":" + jsonStr(WiFi.localIP().toString()) +
                ",\"buttons\":" + String(buttonCount) +
                ",\"freq\":" + String(rxFreq, 3) + "}");
}

void apiListen() {                           // /api/listen?on=1&freq=303.9 or ?on=0 (no arg = toggle)
  float f = argFreq(rxFreq);
  if (!freqOk(f)) return sendErr("frequency must be 300-348, 387-464 or 779-928 MHz");
  rxFreq = f;
  bool on = server.hasArg("on") ? server.arg("on") == "1" : !listening;
  setListening(on);
  sendJson(200, "{\"ok\":true,\"listening\":" + String(listening ? "true" : "false") +
                ",\"freq\":" + String(rxFreq, 3) + "}");
}

// Hold a remote button while this runs (about 3 s). It hops across common remote
// frequencies, measures the strongest signal on each, then goes back to rxFreq.
void apiScan() {
  const float F[] = { 300.000, 303.875, 303.900, 304.250, 310.000, 315.000, 318.000,
                      390.000, 418.000, 433.420, 433.920 };
  const int N = sizeof(F) / sizeof(F[0]);
  int best[N];
  for (int i = 0; i < N; i++) best[i] = -200;
  rf.disableReceive();
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < N; i++) {
      ELECHOUSE_cc1101.SetRx(F[i]);
      delay(2);                                // let the synthesizer settle
      unsigned long t0 = millis();
      while (millis() - t0 < 130) {
        int r = ELECHOUSE_cc1101.getRssi();
        if (r > best[i]) best[i] = r;
        delayMicroseconds(500);
      }
    }
  }
  startReceive();                              // back to the listen frequency (or idle)
  String o = "[";
  for (int i = 0; i < N; i++) {
    if (i) o += ",";
    o += "{\"freq\":" + String(F[i], 3) + ",\"rssi\":" + String(best[i]) + "}";
  }
  sendJson(200, o + "]");
}

void apiButtons() {
  String o = "[";
  for (int i = 0; i < buttonCount; i++) { if (i) o += ","; o += buttonJson(i); }
  sendJson(200, o + "]");
}

void apiSend() {
  if (!server.hasArg("id")) return sendErr("missing id");
  int id = server.arg("id").toInt();
  if (id < 0 || id >= buttonCount) return sendErr("no such button");
  Button& b = buttons[id];
  transmit(b.code, b.bits, b.proto, b.pulse, b.repeat, b.freq);
  sendJson(200, "{\"ok\":true,\"sent\":" + buttonJson(id) + "}");
}

void apiSendCode() {
  unsigned long code = argUL("code", 0);
  unsigned int bits = argUL("bits", 24);
  if (code == 0) return sendErr("missing code");
  float f = argFreq(rxFreq);
  if (!freqOk(f)) return sendErr("frequency must be 300-348, 387-464 or 779-928 MHz");
  transmit(code, bits, argUL("proto", 1), argUL("pulse", 0), argUL("repeat", 10), f);
  sendJson(200, "{\"ok\":true}");
}

void apiLast() {
  String o = "[";
  unsigned long now = millis();
  for (int i = 0; i < heardCount; i++) {
    Heard& h = heard[i];
    if (i) o += ",";
    o += "{\"code\":" + String(h.code) + ",\"bits\":" + String(h.bits) +
         ",\"proto\":" + String(h.proto) + ",\"pulse\":" + String(h.pulse) +
         ",\"freq\":" + String(h.freq, 3) +
         ",\"count\":" + String(h.count) +
         ",\"secondsAgo\":" + String((now - h.lastSeen) / 1000) + "}";
  }
  sendJson(200, o + "]");
}

void apiClearLast() {
  heardCount = 0;
  sendJson(200, "{\"ok\":true}");
}

void apiSave() {
  String device = clean(server.arg("device"));
  String name   = clean(server.arg("name"));
  unsigned long code = argUL("code", 0);
  if (device.length() == 0 || name.length() == 0) return sendErr("device and name are required");
  if (code == 0) return sendErr("missing code");
  if (buttonCount >= MAX_BUTTONS) return sendErr("button list is full");
  float f = argFreq(rxFreq);
  if (!freqOk(f)) return sendErr("frequency must be 300-348, 387-464 or 779-928 MHz");
  Button& b = buttons[buttonCount++];
  b.device = device;
  b.name   = name;
  b.code   = code;
  b.bits   = argUL("bits", 24);
  b.proto  = argUL("proto", 1);
  b.pulse  = argUL("pulse", 0);
  b.repeat = argUL("repeat", 10);
  b.freq   = f;
  saveAll();
  sendJson(200, "{\"ok\":true,\"saved\":" + buttonJson(buttonCount - 1) + "}");
}

void apiDelete() {
  if (!server.hasArg("id")) return sendErr("missing id");
  int id = server.arg("id").toInt();
  if (id < 0 || id >= buttonCount) return sendErr("no such button");
  for (int i = id; i < buttonCount - 1; i++) buttons[i] = buttons[i + 1];
  buttonCount--;
  saveAll();
  sendJson(200, "{\"ok\":true}");
}

// ---------------------------------------------------------------- built-in page
extern const char PAGE[];   // defined in page.cpp

void handleRoot() { server.send(200, "text/html", PAGE); }

// ---------------------------------------------------------------- setup / loop
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n\nRF Hub starting…");

  if (!LittleFS.begin(true)) Serial.println("LittleFS mount failed");
  loadAll();
  Serial.printf("Loaded %d saved buttons\n", buttonCount);

  // radio
  ELECHOUSE_cc1101.setSpiPin(18, 19, 23, 5);   // SCK, MISO, MOSI, CSN: tell the library our pins
  ELECHOUSE_cc1101.setGDO(TX_PIN, RX_PIN);     // GDO0, GDO2
  ELECHOUSE_cc1101.Init();                     // library v3 starts SPI here, so Init must come before getCC1101
  for (int i = 0; i < 5 && !radioOk; i++) {
    radioOk = ELECHOUSE_cc1101.getCC1101();
    Serial.printf("CC1101 check %d: VERSION = 0x%02X\n", i + 1, ELECHOUSE_cc1101.SpiReadStatus(0x31));
    if (!radioOk) delay(200);
  }
  Serial.println(radioOk ? "CC1101 connection OK" : "CC1101 NOT FOUND — check wiring (VCC must be 3V3)");
  ELECHOUSE_cc1101.setMHZ(FREQ_MHZ);
  rf.setReceiveTolerance(60);
  pinMode(TX_PIN, INPUT);                    // GDO0 is only driven by us while sending
  startReceive();

  // wifi
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Joining WiFi");
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) { delay(400); Serial.print("."); }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi OK — open http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi FAILED — check name/password and that it's a 2.4 GHz network. Will keep retrying.");
  }
  WiFi.setAutoReconnect(true);

  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.printf("Also at http://%s.local\n", HOSTNAME);
  }

  server.on("/", handleRoot);
  server.on("/api/status", apiStatus);
  server.on("/api/buttons", apiButtons);
  server.on("/api/send", apiSend);
  server.on("/api/sendcode", apiSendCode);
  server.on("/api/last", apiLast);
  server.on("/api/clearlast", apiClearLast);
  server.on("/api/save", apiSave);
  server.on("/api/delete", apiDelete);
  server.on("/api/listen", apiListen);
  server.on("/api/scan", apiScan);
  server.onNotFound([]() { cors(); server.send(404, "text/plain", "not found"); });
  server.begin();
}

void loop() {
  server.handleClient();

  if (rf.available()) {
    unsigned long code = rf.getReceivedValue();
    unsigned int bits  = rf.getReceivedBitlength();
    unsigned int proto = rf.getReceivedProtocol();
    unsigned int pulse = rf.getReceivedDelay();
    if (code != 0 && bits >= MIN_BITS) recordHeard(code, bits, proto, pulse);
    rf.resetAvailable();
  }

  // signal meter: sample the radio's signal strength every 20 ms and keep the peak
  static unsigned long lastRssi = 0;
  if (listening && radioOk && millis() - lastRssi >= 20) {
    lastRssi = millis();
    int r = ELECHOUSE_cc1101.getRssi();
    if (r > rssiPeak) rssiPeak = r;
  }

  // WiFi watchdog: if we drop off for 30 s, kick a reconnect
  static unsigned long lastOk = millis();
  if (WiFi.status() == WL_CONNECTED) lastOk = millis();
  else if (millis() - lastOk > 30000) { WiFi.reconnect(); lastOk = millis(); }
}
