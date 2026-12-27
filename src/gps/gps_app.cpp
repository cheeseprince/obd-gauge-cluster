// gps_app.cpp — see gps_app.h.
#include "gps_app.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_flash.h>

#include "../button_input.h"
#include "../ui.h"
#include "../wifi_cred_store.h"
#include "arrows.h"
#include "camera_db.h"
#include "data_slot.h"
#include "gps_input.h"
#include "gps_policy.h"
#include "gps_view.h"
#include "localtime.h"
#include "tz_db.h"

extern const uint8_t kTzStart[] asm("_binary_data_tz_bin_start");
extern const uint8_t kTzEnd[] asm("_binary_data_tz_bin_end");

namespace {

// The camera list lives in flash the partition table does not cover: this board's
// table stops at 8 MB of the 16 MB chip. Registering the slots at run time leaves
// the table, and so the firmware slots and settings, untouched.
constexpr uint32_t kSlotAddr[2] = {0x800000, 0xC00000};
constexpr uint32_t kSlotSize = 0x400000;

constexpr uint32_t kZoneEveryMs = 30000;
constexpr uint32_t kClockEveryMs = 15UL * 60 * 1000;
constexpr uint32_t kClockRetryMs = 10000;

TzDb g_tz;
GpsSnap g_snap;
GpsView g_view;
GeoLocation g_live;   // from GPS, RAM only; settings.geo (stored) follows it by the 25-mile rule

CameraDb g_db;
HeadingTracker g_heading;
int64_t g_rtcNow = 0;                  // wall clock, for the age of the camera list (0 = not known)
uint32_t g_dataVersion = 0;            // Unix time the camera list was downloaded
const esp_partition_t* g_part[2] = {nullptr, nullptr};
int g_slot = -1;                       // the one in use
int64_t g_checked = 0, g_asked = 0;    // NVS: last update check, last time the driver was asked
bool g_haveWifi = false;

bool loadCameras() {
  const esp_partition_t** part = g_part;
  bool valid[2] = {false, false};
  uint32_t version[2] = {0, 0};
  for (int i = 0; i < 2; i++) {
    char label[8];
    snprintf(label, sizeof label, "cams%d", i);
    const esp_err_t e = esp_partition_register_external(esp_flash_default_chip, kSlotAddr[i], kSlotSize, label,
                                                        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_UNDEFINED,
                                                        &part[i]);
    if (e != ESP_OK) { Serial.printf("[CAMS] slot %d: %s\n", i, esp_err_to_name(e)); part[i] = nullptr; continue; }
    const void* p;
    esp_partition_mmap_handle_t h;
    if (esp_partition_mmap(part[i], 0, kSlotSize, ESP_PARTITION_MMAP_DATA, &p, &h) != ESP_OK) continue;
    SlotInfo info;
    valid[i] = parseSlot((const uint8_t*)p, kSlotSize, info);
    version[i] = info.version;
    esp_partition_munmap(h);
  }
  const int pick = chooseSlot(valid[0], version[0], valid[1], version[1]);
  if (pick < 0) return false;
  const void* p;
  esp_partition_mmap_handle_t h;  // stays mapped for good
  if (esp_partition_mmap(part[pick], 0, kSlotSize, ESP_PARTITION_MMAP_DATA, &p, &h) != ESP_OK) return false;
  SlotInfo info;
  if (!parseSlot((const uint8_t*)p, kSlotSize, info) || !g_db.open(info.payload, info.length)) return false;
  g_dataVersion = info.version;
  g_slot = pick;
  Serial.printf("[CAMS] slot %d, %u cameras\n", pick, (unsigned)g_db.count());
  return true;
}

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

void buildView(uint32_t now, const Settings& s, bool camerasShown) {
  const GpsFix& f = g_snap.fix;
  g_view.fix = f;
  g_view.st = g_snap.st;
  g_view.silent = g_snap.silent;
  g_view.camData = g_db.count() > 0;
  g_view.mode = g_heading.mode();
  g_view.rangeLabel = camRangeLabel(s.camRange, s.metric);
  g_view.n = camerasShown && !g_snap.silent   // no arrows from an old position
                 ? arrowsForFix(f, g_db, g_heading, camRangeM(s.camRange), g_view.arrows, GpsView::kMaxArrows) : 0;
  g_view.camAge[0] = '\0';
  if (g_dataVersion && g_rtcNow > g_dataVersion)
    snprintf(g_view.camAge, sizeof g_view.camAge, "[ %d days ]", (int)((g_rtcNow - g_dataVersion) / 86400));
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
  if (!loadCameras()) Serial.println("[CAMS] no camera list");
  Preferences p;
  p.begin("cams", true);
  g_checked = p.getLong64("checked", 0);
  g_asked = p.getLong64("asked", 0);
  p.end();
  WifiCredList wifi;
  credLoad(wifi);
  g_haveWifi = wifi.n > 0;
  memset(&wifi, 0, sizeof wifi);   // only the count was wanted
  ui::setGps(&g_view);
}

void tick(uint32_t now, Settings& s, const NavState& nav) {
  static uint32_t lastRmc = 0, lastBuild = 0, lastZone = 0, rateMs = 0, rateN = 0;
  static bool wasSilent = true, wasAuto = true, seen = false;
  static View lastView = View::Quad;
  static uint8_t lastRange = 0xFF;

  gpsInput::get(g_snap);
  g_rtcNow = nav.rtcValid ? wallSeconds(nav.rtcNow) : 0;
  if (g_snap.seen && !seen) {      // a GPS is fitted: show its menu rows and the Cameras page
    seen = true;
    menuSetGps(true);
    nav::setCamerasPage(true);
  }
  if (g_snap.silent != wasSilent) {
    wasSilent = g_snap.silent;
    Serial.printf("[GPS] %s\n", wasSilent ? "no data" : "receiving");
  }
  const bool newRmc = g_snap.st.rmcCount != lastRmc;
  if (newRmc) {  // one per receiver update, about once a second
    lastRmc = g_snap.st.rmcCount;
    g_heading.update(g_snap.fix);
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
  const bool changed = nav.view != lastView || s.camRange != lastRange;
  if (newRmc || changed || now - lastBuild >= 1000) {
    lastView = nav.view;
    lastRange = s.camRange;
    lastBuild = now;
    buildView(now, s, nav.view == View::Cameras);
  }
}

uint32_t cameraCount() { return g_db.count(); }
uint32_t cameraVersion() { return g_dataVersion; }
const esp_partition_t* spareSlot() { return g_part[g_slot == 0 ? 1 : 0]; }

bool askUpdateNow() {
  if (!g_snap.seen || !g_haveWifi || !g_rtcNow || !cameraAskDue(g_rtcNow, g_dataVersion, g_checked, g_asked)) return false;
  if (driving()) return false;
  g_asked = g_rtcNow;
  Preferences p;
  p.begin("cams", false);
  p.putLong64("asked", g_asked);
  p.end();
  return true;
}
bool driving() { return !g_snap.silent && g_snap.fix.valid && g_snap.fix.speedMph > 3; }

void cameraDate(char* buf, size_t len) {
  if (!g_dataVersion) { snprintf(buf, len, "none"); return; }
  const CivilTime c = fromUnix(g_dataVersion);
  snprintf(buf, len, "%04d-%02d-%02d", c.year, c.month, c.day);
}

}  // namespace gpsApp
