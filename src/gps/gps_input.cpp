// gps_input.cpp — see gps_input.h.
#include "gps_input.h"

#include <Arduino.h>

namespace {

constexpr int kRx = 18, kTx = 17;         // ESP32 side; CrowPanel port J15
constexpr uint32_t kSilentMs = 3000;
constexpr int kMaxBytesPerPass = 64;      // 9600 baud delivers about 3 per 3 ms pass

NmeaParser g_parser;                      // core 0 only
GpsSnap g_snap;                           // guarded by g_mux
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

uint32_t g_cfgMs = 0, g_cfgUnwanted = 0;  // when the output config was last sent

// $PCAS03 output config: at 9600 baud the receiver's full output does not fit in
// one second and falls several seconds behind. Keep GGA, GSA and RMC every fix,
// GSV every third, and the antenna text; turn off GLL, VTG and ZDA. The receiver
// does not store this, so it is resent whenever those sentences reappear.
void configure(uint32_t now) {
  char cmd[64];
  //                 GGA GLL GSA GSV RMC VTG ZDA ANT ...
  nmeaCommand("PCAS03,1,0,1,3,1,0,0,1,,,,,,,,,,", cmd, sizeof cmd);
  Serial1.print(cmd);
  g_cfgMs = now;
  g_cfgUnwanted = g_parser.status().unwanted;
}

}  // namespace

namespace gpsInput {

void begin() {
  Serial1.setRxBufferSize(2048);  // about 2 s of data; must be set before begin()
  Serial1.begin(9600, SERIAL_8N1, kRx, kTx);
}

void poll() {
  static uint32_t lastSentences = 0, lastSentenceMs = 0, lastPublish = 0, firstFixMs = 0;
  const uint32_t now = millis();
  for (int i = 0; i < kMaxBytesPerPass && Serial1.available(); i++)
    g_parser.feed((char)Serial1.read(), now);

  const GpsStatus& st = g_parser.status();
  const bool fresh = st.sentences != lastSentences;
  if (fresh) { lastSentences = st.sentences; lastSentenceMs = now; }
  if (st.unwanted != g_cfgUnwanted && now - g_cfgMs > 5000) configure(now);
  if (!firstFixMs && g_parser.everValid()) firstFixMs = g_parser.lastValidMs();

  // Publish new data at once; otherwise 4x a second, so "silent" and "stale" appear.
  if (!fresh && now - lastPublish < 250) return;
  lastPublish = now;
  // Counted in valid SENTENCES, not bytes: an unconnected RX pin can pick up noise.
  // Work on a static copy (core 0 only): it is too big for this task's stack.
  static GpsSnap s;
  s.fix = g_parser.currentFix(now);
  s.st = st;
  s.seen = st.sentences > 0;
  s.silent = !s.seen || now - lastSentenceMs > kSilentMs;
  s.lastFixMs = g_parser.lastValidMs();
  s.firstFixMs = firstFixMs;
  portENTER_CRITICAL(&g_mux);
  g_snap = s;
  portEXIT_CRITICAL(&g_mux);
}

void get(GpsSnap& out) {
  portENTER_CRITICAL(&g_mux);
  out = g_snap;
  portEXIT_CRITICAL(&g_mux);
}

}  // namespace gpsInput
