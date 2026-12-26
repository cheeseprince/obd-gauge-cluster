// gps_app.cpp — see gps_app.h.
#include "gps_app.h"

#include <Arduino.h>

#include "../button_input.h"
#include "../ui.h"
#include "gps_input.h"
#include "gps_policy.h"
#include "gps_view.h"
#include "localtime.h"
#include "tz_db.h"

extern const uint8_t kTzStart[] asm("_binary_data_tz_bin_start");
extern const uint8_t kTzEnd[] asm("_binary_data_tz_bin_end");

namespace {

constexpr uint32_t kZoneEveryMs = 30000;
constexpr uint32_t kClockEveryMs = 15UL * 60 * 1000;
constexpr uint32_t kClockRetryMs = 10000;

TzDb g_tz;
GpsSnap g_snap;
GpsView g_view;
GeoLocation g_live;   // from GPS, RAM only; settings.geo (stored) follows it by the 25-mile rule

// Zone record for a stored location (offset + DST flag); only its letters matter here.
const TzZone* zoneFor(const GeoLocation& g) {
  if (!geoValid(g)) return nullptr;
  for (uint32_t i = 0; i < g_tz.zoneCount(); i++)
    if (g_tz.zone(i).stdOffsetMin == g.tzStd * 60 && (g_tz.zone(i).dstRule != 0) == g.dst) return &g_tz.zone(i);
  return nullptr;
}

// The location in force: live GPS in Auto, otherwise the stored one.
const GeoLocation& activeGeo(const Settings& s) { return s.geoAuto && geoValid(g_live) ? g_live : s.geo; }

// Location and time zone from a valid position. A typed-in location always wins.
void updateLocation(Settings& s) {
  if (!s.geoAuto) return;
  const int z = g_tz.find(g_snap.fix.lat, g_snap.fix.lon);
  if (z < 0) return;  // offshore or outside the US: keep the last known zone and place
  GeoLocation g;
  g.lat = (float)g_snap.fix.lat;
  g.lon = (float)g_snap.fix.lon;
  g.tzStd = g_tz.zone(z).stdOffsetMin / 60;  // every US zone is a whole hour
  g.dst = g_tz.zone(z).dstRule != 0;
  g_live = g;
  if (locationNeedsSave(s.geo, g)) {
    s.geo = g;
    saveSettings(s);
    Serial.printf("[GPS] location saved, UTC%+d%s\n", g.tzStd, g.dst ? " with DST" : "");  // no coordinates in logs
  }
}

// Set the RTC from GPS: at the first fix, then every 15 minutes, only if it is off.
// Needs a real position: before that a receiver's time can still be wrong.
void updateClock(uint32_t now, const Settings& s, const NavState& nav) {
  static bool good = false;
  static uint32_t last = 0;
  static int lastOff = 0;
  const GeoLocation& geo = activeGeo(s);
  if (!g_snap.fix.timeValid || !geoValid(geo)) return;
  // A new zone or a DST change must not wait for the 15-minute check.
  const int off = geo.tzStd * 60 + (geo.dst && usDstInEffect(g_snap.fix.utcUnix, geo.tzStd * 60) ? 60 : 0);
  if (off != lastOff) { lastOff = off; last = 0; }
  if (last && now - last < (good ? kClockEveryMs : kClockRetryMs)) return;
  last = now;
  const DateTime want = gpsLocal(g_snap.fix.utcUnix, geo);
  good = !clockNeedsSet(nav.rtcValid, nav.rtcNow, want);
  if (!good) {
    buttonInput::requestRtcSet(want);  // written by core 0; checked again in 10 s
    Serial.println("[GPS] clock set");
  }
}

void buildView(uint32_t now, const Settings& s) {
  const GpsFix& f = g_snap.fix;
  g_view.fix = f;
  g_view.st = g_snap.st;
  g_view.silent = g_snap.silent;
  g_view.pos[0] = g_view.when[0] = '\0';
  if (f.valid && !g_snap.silent) snprintf(g_view.pos, sizeof g_view.pos, "%.4f, %.4f", f.lat, f.lon);
  if (f.timeValid && !g_snap.silent) {
    static const TzZone kUtc{0, 0, "UTC", "UTC"};  // no zone yet: UTC rather than a guess
    const TzZone* z = zoneFor(activeGeo(s));
    formatLocal(f.utcUnix, z ? *z : kUtc, g_view.when, sizeof g_view.when);
  }
  g_view.firstFixS = g_snap.firstFixMs ? (int32_t)(g_snap.firstFixMs / 1000) : -1;
  g_view.lastFixS = !g_snap.firstFixMs ? -1
                    : (int32_t)(now - g_snap.lastFixMs) < 0 ? 0 : (int32_t)((now - g_snap.lastFixMs) / 1000);
  g_view.seq++;
}

}  // namespace

namespace gpsApp {

void begin(Settings& s) {
  if (!g_tz.open(kTzStart, (size_t)(kTzEnd - kTzStart))) Serial.println("[GPS] time zone data BAD");
  // The WiFi portal asks for a UTC offset but not about DST: work that out here,
  // so a typed-in location in Arizona or Hawaii does not get DST applied.
  if (geoValid(s.geo)) s.geo.dst = g_tz.dstAt(s.geo.lat, s.geo.lon, s.geo.tzStd * 60, s.geo.dst);
  ui::setGps(&g_view);
}

void tick(uint32_t now, Settings& s, const NavState& nav) {
  static uint32_t lastRmc = 0, lastBuild = 0, lastZone = 0, rateMs = 0, rateN = 0;
  static bool wasSilent = true, wasAuto = true, seen = false;

  gpsInput::get(g_snap);
  if (g_snap.seen && !seen) { seen = true; menuSetGps(true); }   // show the Location row
  if (g_snap.silent != wasSilent) {
    wasSilent = g_snap.silent;
    Serial.printf("[GPS] %s\n", wasSilent ? "no data" : "receiving");
  }
  const bool newRmc = g_snap.st.rmcCount != lastRmc;
  if (newRmc) {  // one per receiver update, about once a second
    lastRmc = g_snap.st.rmcCount;
    if (g_snap.fix.valid) {
      if (!lastZone || now - lastZone > kZoneEveryMs || s.geoAuto != wasAuto) { lastZone = now; updateLocation(s); }
      updateClock(now, s, nav);
    }
    wasAuto = s.geoAuto;
  }
  if (now - rateMs >= 5000) {  // averaged: satellite messages come only every third second
    g_view.rate = rateMs ? (g_snap.st.sentences - rateN) * 1000.0f / (now - rateMs) : 0;
    rateMs = now;
    rateN = g_snap.st.sentences;
  }
  if (newRmc || now - lastBuild >= 1000) {
    lastBuild = now;
    buildView(now, s);
  }
}

}  // namespace gpsApp
