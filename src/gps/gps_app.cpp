// gps_app.cpp — see gps_app.h.
#include "gps_app.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_flash.h>

#include <algorithm>
#include <cmath>
#include <new>

#include "../button_input.h"
#include "../sd_log.h"
#include "../ui.h"
#include "../wifi_cred_store.h"
#include "arrows.h"
#include "auto_zoom.h"
#include "camera_db.h"
#include "data_slot.h"
#include "gps_input.h"
#include "gps_map.h"
#include "gps_policy.h"
#include "gps_view.h"
#include "localtime.h"
#include "map_warp.h"
#include "motion.h"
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
constexpr uint32_t kFrameMs = 60;                        // Cameras page over a map: at most this often
constexpr uint32_t kMapEveryMs = 100, kNoMapEveryMs = 1000;   // pause between map drawings; without a map here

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

// Everything the street map needs, allocated when the map starts.
struct MapState {
  Motion motion;               // where to draw the map between GPS reports
  AutoZoom zoom;               // map scale: follows the cameras
  CameraHit hits[GpsView::kMaxDots];
  // Cameras in range at the latest report, as metres east and north of it. Every frame
  // moves them with the vehicle, which is far cheaper than searching again.
  struct Near { float e, n; uint8_t brand, nDirs, dirs[8]; } near[GpsView::kMaxDots];
  size_t nNear = 0;
  double lat = 0, lon = 0;     // the report they were measured from
  GpsView::Dot dots[GpsView::kMaxDots];
  // the picture being drawn
  uint32_t no = 0, ms = 0;
  bool waiting = false;
};
MapState* g_map = nullptr;     // nullptr = no map: plain arrows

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

MapScene mapScene(uint32_t now, bool night) {
  const Motion::Pose p = g_map->motion.at(now);
  MapScene m;
  m.lat = p.lat;
  m.lon = p.lon;
  m.headingDeg = p.headingDeg;
  m.mPerPx = p.mPerPx;
  m.night = night;
  return m;
}

// The Cameras page over the map. False if there is no picture to show: plain arrows then.
bool buildMapView(uint32_t now, bool night) {
  const MapScene m = mapScene(now, night);
  MapScene drawn;
  g_view.map = gpsMap::image(m, drawn);
  if (!g_view.map) return false;
  g_view.mapW = MapRenderer::kW;
  g_view.mapH = MapRenderer::kH;
  g_view.warp = warpFor(m, drawn, MapRenderer::kW, MapRenderer::kH, 480, 320);
  g_view.mPerPx = m.mPerPx;
  g_view.mapHeading = (float)m.headingDeg;
  // Cameras as seen from exactly the place the map is shown for, nearest first.
  float oe, on;
  groundOffset(g_map->lat, g_map->lon, m.lat, m.lon, oe, on);
  CameraHit* const hits = g_map->hits;
  const size_t n = g_map->nNear;
  for (size_t i = 0; i < n; i++) {
    const float e = g_map->near[i].e - oe, no = g_map->near[i].n - on;
    CameraHit h{};
    h.distM = std::sqrt(e * e + no * no);
    h.bearingDeg = std::atan2(e, no) * 57.2957795f;
    if (h.bearingDeg < 0) h.bearingDeg += 360;
    h.brand = g_map->near[i].brand;
    h.rec = (uint32_t)i;
    hits[i] = h;
  }
  std::sort(hits, hits + n, [](const CameraHit& a, const CameraHit& b) { return a.distM < b.distM; });
  for (size_t i = 0; i < n; i++) {
    const MapState::Near& c = g_map->near[hits[i].rec];
    GpsView::Dot& d = g_map->dots[i];
    d.deg = (float)(hits[i].bearingDeg - m.headingDeg);
    d.distM = (float)hits[i].distM;
    d.nDirs = c.nDirs;
    memcpy(d.dirs, c.dirs, sizeof d.dirs);
  }
  g_view.dots = g_map->dots;
  g_view.nDots = n;
  g_view.n = buildArrows(hits, n, m.headingDeg, g_view.arrows, GpsView::kMaxArrows);
  return true;
}

// Three speeds:
//   once a second  a new position: search the cameras, update motion and zoom
//   now and then   ask the map task for a new picture, when the last one no longer
//                  covers the screen well; for where we will be when it is ready
//   every frame    slide and turn that picture, and place dots and arrows on it
// Returns true when the page should be drawn again now.
bool mapTick(uint32_t now, const Settings& s, bool changed, bool newRmc, bool night, uint32_t lastBuild) {
  MapState& m = *g_map;
  if (newRmc || changed) {
    const GpsFix& f = g_snap.fix;
    const double range = camRangeM(s.camRange);
    const size_t n = g_db.query(f.lat, f.lon, range, m.hits, GpsView::kMaxDots);
    const double scale = m.zoom.update(m.hits, n, range);
    m.motion.report(f.lat, f.lon, f.courseValid ? f.speedMph : 0, f.courseDeg, g_heading.headingDeg(), scale, now);
    m.lat = f.lat;
    m.lon = f.lon;
    m.nNear = n;
    for (size_t i = 0; i < n; i++) {
      const double b = m.hits[i].bearingDeg * 0.01745329252;
      MapState::Near& c = m.near[i];
      c.e = (float)(m.hits[i].distM * sin(b));
      c.n = (float)(m.hits[i].distM * cos(b));
      c.brand = m.hits[i].brand;
      c.nDirs = (uint8_t)g_db.directions(m.hits[i], c.dirs);
    }
  }
  const bool arrived = m.waiting && gpsMap::finished(m.no);
  if (arrived) m.waiting = false;
  const bool moving = m.motion.moving(now);
  if (!m.waiting && (changed || now - m.ms >= (g_view.map ? kMapEveryMs : kNoMapEveryMs))) {
    MapScene drawn;
    const bool have = gpsMap::image(mapScene(now, night), drawn) != nullptr;
    const MapScene ahead = mapScene(now + std::min(gpsMap::lastDrawMs(), (uint32_t)800), night);
    const WarpGap g = have ? warpGap(ahead, drawn) : WarpGap{};
    // Moving: only when the picture runs out. Standing: once more, exactly in place.
    const bool due = !have || (moving ? g.px > 36 || g.deg > 8 || g.ratio > 1.12f
                                      : g.px > 1 || g.deg > 0.5f || g.ratio > 1.01f);
    if (due) {
      m.no = gpsMap::request(ahead);
      m.ms = now;
      m.waiting = m.no != 0;
    }
  }
  return arrived || (g_view.map && moving && now - lastBuild >= kFrameMs);
}

void buildView(uint32_t now, const Settings& s, bool camerasShown, bool night) {
  const GpsFix& f = g_snap.fix;
  g_view.fix = f;
  g_view.st = g_snap.st;
  g_view.silent = g_snap.silent;
  g_view.camData = g_db.count() > 0;
  g_view.mode = g_heading.mode();
  g_view.rangeLabel = camRangeLabel(s.camRange, s.metric);
  g_view.n = g_view.nDots = 0;
  g_view.map = nullptr;
  if (camerasShown && f.valid && !g_snap.silent && !(g_map && buildMapView(now, night)))   // never from an old position
    g_view.n = arrowsForFix(f, g_db, g_heading, camRangeM(s.camRange), g_view.arrows, GpsView::kMaxArrows);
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

void tick(uint32_t now, Settings& s, const NavState& nav, bool night) {
  static uint32_t lastRmc = 0, lastBuild = 0, lastZone = 0, rateMs = 0, rateN = 0;
  static bool wasSilent = true, wasAuto = true, seen = false, mapTried = false, lastNight = false;
  static View lastView = View::Quad;
  static uint8_t lastRange = 0xFF;

  gpsInput::get(g_snap);
  g_rtcNow = nav.rtcValid ? wallSeconds(nav.rtcNow) : 0;
  if (g_snap.seen && !seen) {      // a GPS is fitted: show its menu rows and the Cameras page
    seen = true;
    menuSetGps(true);
    nav::setCamerasPage(true);
  }
  if (seen && !mapTried && sdHasMap()) {   // also when a card with a map is put in later
    mapTried = true;
    void* mem = heap_caps_malloc(sizeof(MapState), MALLOC_CAP_SPIRAM);
    if (mem && gpsMap::start()) g_map = new (mem) MapState();
    Serial.println(g_map ? "[MAP] on" : "[MAP] off: not enough memory");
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
  const bool page = nav.view == View::Cameras;
  const bool changed = nav.view != lastView || s.camRange != lastRange || (g_map && night != lastNight);
  bool frame = false;
  if (g_map) {
    if (page && g_snap.fix.valid && !g_snap.silent) frame = mapTick(now, s, changed, newRmc, night, lastBuild);
    else {                          // start afresh next time: no gliding in from an old place
      g_map->waiting = false;
      g_map->motion.reset();
      g_map->zoom.reset();
    }
  }
  if (frame || newRmc || changed || now - lastBuild >= 1000) {
    lastView = nav.view;
    lastRange = s.camRange;
    lastNight = night;
    lastBuild = now;
    buildView(now, s, page, night);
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
