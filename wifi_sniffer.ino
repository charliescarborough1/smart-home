// wifi_sniffer.ino
// Passive Wi-Fi activity logger for the original ESP32 (ESP-WROOM-32).
//
// Joins your Wi-Fi as a normal client, turns on promiscuous mode on the same
// channel, and counts frames/bytes per device (802.11 headers only; payloads
// are encrypted and are never read). Every REPORT_MS it sends one batched UDP
// summary to the logging host (your home server).
//
// Only 2.4 GHz. Devices on 5 GHz will not appear.
// Use only on a network you own or have permission to monitor.

#include <WiFi.h>
#include <WiFiUdp.h>
#include "esp_wifi.h"

// ======================= EDIT THESE =======================
const char*    WIFI_SSID        = "YOUR_WIFI_SSID";      // must be your 2.4 GHz network
const char*    WIFI_PASS        = "YOUR_WIFI_PASSWORD";
const char*    LOG_HOST         = "YOUR_LOG_HOST_IP";        // home server's IP address
const uint16_t LOG_PORT         = 5514;
const uint32_t REPORT_MS        = 10000;                 // report every 10 s
const bool     ONLY_MY_NETWORK  = true;                  // ignore neighbours' networks
// ==========================================================

#define MAX_DEVICES 128

struct Dev {
  uint8_t  mac[6];
  uint32_t frames;
  uint32_t upBytes;     // client -> router
  uint32_t downBytes;   // router -> client
  uint32_t dataFrames;
  uint32_t mgmtFrames;
  int32_t  rssiSum;     // RSSI only measured on frames the client itself sent
  uint32_t rssiCount;
};

static Dev      devs[MAX_DEVICES];
static int      ndev = 0;
static uint32_t droppedDevs = 0;
static uint8_t  myBssid[6];
static uint8_t  myMac[6];
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static WiFiUDP  udp;

// Runs in the Wi-Fi task for every received frame.
static void sniffCb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA) return;

  const wifi_promiscuous_pkt_t* pkt = (const wifi_promiscuous_pkt_t*)buf;
  const uint8_t* p = pkt->payload;
  uint16_t len = pkt->rx_ctrl.sig_len;
  if (len < 24) return;

  bool toDS   = p[1] & 0x01;
  bool fromDS = p[1] & 0x02;
  const uint8_t* a1 = p + 4;
  const uint8_t* a2 = p + 10;
  const uint8_t* a3 = p + 16;

  // Work out which address is the BSSID (the router) for this frame.
  const uint8_t* bssid;
  if (type == WIFI_PKT_MGMT)        bssid = a3;
  else if (!toDS && !fromDS)        bssid = a3;
  else if (toDS && !fromDS)         bssid = a1;
  else if (!toDS && fromDS)         bssid = a2;
  else                              return;   // WDS bridge frames: ignore

  if (ONLY_MY_NETWORK && memcmp(bssid, myBssid, 6) != 0) return;

  // Work out the client device and the direction of travel.
  const uint8_t* client;
  bool up;
  if (type == WIFI_PKT_DATA) {
    if (toDS) { client = a2; up = true;  }
    else      { client = a1; up = false; }
  } else {
    if (memcmp(a2, bssid, 6) == 0) { client = a1; up = false; }
    else                           { client = a2; up = true;  }
  }

  if (client[0] & 0x01) return;                    // broadcast / multicast
  if (memcmp(client, bssid, 6) == 0) return;       // the router itself
  if (memcmp(client, myMac, 6) == 0) return;       // this ESP32

  portENTER_CRITICAL(&mux);
  int i = -1;
  for (int k = 0; k < ndev; k++) {
    if (memcmp(devs[k].mac, client, 6) == 0) { i = k; break; }
  }
  if (i < 0 && ndev < MAX_DEVICES) {
    i = ndev++;
    memset(&devs[i], 0, sizeof(Dev));
    memcpy(devs[i].mac, client, 6);
  }
  if (i >= 0) {
    Dev& d = devs[i];
    d.frames++;
    if (up) {
      d.upBytes += len;
      d.rssiSum += pkt->rx_ctrl.rssi;
      d.rssiCount++;
    } else {
      d.downBytes += len;
    }
    if (type == WIFI_PKT_DATA) d.dataFrames++; else d.mgmtFrames++;
  } else {
    droppedDevs++;
  }
  portEXIT_CRITICAL(&mux);
}

static bool connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

static void report() {
  static Dev snap[MAX_DEVICES];
  int n;
  uint32_t dropped;

  // Take a snapshot and reset the counters while holding the lock briefly.
  portENTER_CRITICAL(&mux);
  n = ndev;
  dropped = droppedDevs;
  memcpy(snap, devs, sizeof(Dev) * n);
  for (int k = 0; k < n; k++) {
    devs[k].frames = devs[k].upBytes = devs[k].downBytes = 0;
    devs[k].dataFrames = devs[k].mgmtFrames = 0;
    devs[k].rssiSum = 0; devs[k].rssiCount = 0;
  }
  portEXIT_CRITICAL(&mux);

  // Batch lines into UDP packets of roughly 1 KB.
  char out[1100];
  size_t used = 0;
  auto flush = [&]() {
    if (used == 0) return;
    udp.beginPacket(LOG_HOST, LOG_PORT);
    udp.write((const uint8_t*)out, used);
    udp.endPacket();
    used = 0;
  };

  char line[120];
  int ln = snprintf(line, sizeof(line), "H,%lu,%d,%d,%lu\n",
                    (unsigned long)(millis() / 1000), WiFi.channel(), n,
                    (unsigned long)dropped);
  memcpy(out + used, line, ln); used += ln;

  for (int k = 0; k < n; k++) {
    const Dev& d = snap[k];
    if (d.frames == 0) continue;
    int avg = d.rssiCount ? (int)(d.rssiSum / (int32_t)d.rssiCount) : 0;
    ln = snprintf(line, sizeof(line),
                  "D,%02x:%02x:%02x:%02x:%02x:%02x,%lu,%lu,%lu,%lu,%lu,%d\n",
                  d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5],
                  (unsigned long)d.frames, (unsigned long)d.upBytes,
                  (unsigned long)d.downBytes, (unsigned long)d.dataFrames,
                  (unsigned long)d.mgmtFrames, avg);
    if (used + ln > sizeof(out)) flush();
    memcpy(out + used, line, ln); used += ln;
  }
  flush();
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nESP32 Wi-Fi activity logger");

  if (!connectWifi()) {
    Serial.println("Wi-Fi connect failed; rebooting in 5 s");
    delay(5000);
    ESP.restart();
  }
  WiFi.macAddress(myMac);
  memcpy(myBssid, WiFi.BSSID(), 6);
  Serial.printf("Joined %s on channel %d, IP %s\n", WIFI_SSID, WiFi.channel(),
                WiFi.localIP().toString().c_str());
  Serial.printf("Logging to %s:%u\n", LOG_HOST, LOG_PORT);

  wifi_promiscuous_filter_t filt;
  filt.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&sniffCb);
  esp_wifi_set_promiscuous(true);
}

void loop() {
  static uint32_t last = 0;

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi lost, reconnecting...");
    WiFi.reconnect();
    delay(3000);
    return;
  }

  if (millis() - last >= REPORT_MS) {
    last = millis();
    report();
  }
  delay(50);
}
