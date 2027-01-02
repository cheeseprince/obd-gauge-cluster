// Host UI snapshot tool: renders the REAL firmware quad UI (ui.cpp + LVGL)
// into PPM images — pixel-exact previews of what the 480x320 panel shows.
#include <cstdlib>
#include <initializer_list>
#include <lvgl.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <utility>
#include "demo_map.h"
#include "gps/map_font.h"
#include "ui.h"
#include "readouts.h"
#include "gauge_model.h"
#include "settings.h"
#include "settings_menu.h"
#include "sd_log.h"
#include "vehicle_active.h"
extern const VehicleProfile GM_SIERRA_LZ0_PROFILE;

// Log status is a stub here; make it settable so the status-bar previews can
// exercise every state (On=green, Err=red, NoCard="No SD Card", Off=grey).
static LogStatus g_snapLog = LogStatus::On;

static lv_color_t fb[480 * 320];                 // captured framebuffer (RGB565)
static lv_disp_draw_buf_t drawBuf;
static lv_color_t buf1[480 * 320];

static void flushCb(lv_disp_drv_t* d, const lv_area_t* a, lv_color_t* px) {
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++)
      fb[y * 480 + x] = *px++;
  lv_disp_flush_ready(d);
}

static void dumpPpm(const char* path) {
  FILE* f = fopen(path, "wb");
  fprintf(f, "P6\n480 320\n255\n");
  for (int i = 0; i < 480 * 320; i++) {
    uint16_t c = fb[i].full;
    uint8_t rgb[3] = { (uint8_t)(((c >> 11) & 0x1F) * 255 / 31),
                       (uint8_t)(((c >> 5)  & 0x3F) * 255 / 63),
                       (uint8_t)(( c        & 0x1F) * 255 / 31) };
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

int main() {
  lv_init();
  lv_disp_draw_buf_init(&drawBuf, buf1, nullptr, 480 * 320);
  static lv_disp_drv_t drv; lv_disp_drv_init(&drv);
  drv.hor_res = 480; drv.ver_res = 320;
  drv.draw_buf = &drawBuf; drv.flush_cb = flushCb;
  lv_disp_drv_register(&drv);

  g_activeProfile = &GM_SIERRA_LZ0_PROFILE;   // render the GM Duramax profile
  // Default Settings: detectedName is empty, so the splash captions itself from
  // the active profile above -- which is what these previews are meant to show.
  // A detected identity would override it (see vinDisplayIdentity).
  static const Settings snapshotCfg{};
  ui::begin(snapshotCfg);
  ui::suppressAlarms(true);        // no alarm overlay in these previews
  // (BT icon starts gray; showStatus(nullptr) below links it blue after the
  //  gray-state capture.)

  // Realistic values straight from the 2026-07-17 drive medians/peaks.
  GaugeSet gs{};
  auto set = [&](StatId id, float v){ gs.g[(int)id].value = v; gs.g[(int)id].peak = v; gs.g[(int)id].valid = true; };
  set(StatId::Trans,126); set(StatId::Coolant,216); set(StatId::OilP,42.5f); set(StatId::Egt,584);
  set(StatId::Boost,8.1f); set(StatId::Hp,184); set(StatId::Rpm,1650); set(StatId::Load,47);
  set(StatId::DpfDp,6.2f); set(StatId::FuelRate,2.4f); set(StatId::Nox,135); set(StatId::Rail,9771);
  set(StatId::FuelLevel,34); set(StatId::DslFill,15.8f); set(StatId::Def,81); set(StatId::DefFill,1.0f);
  set(StatId::MpgInst,24.8f); set(StatId::MpgAvg,22.3f); set(StatId::Gal100mi,4.5f); set(StatId::L100km,10.6f);
  set(StatId::Maf,28); set(StatId::Egr,24); set(StatId::Cac,174); set(StatId::Intake,86);
  set(StatId::Speed,62); set(StatId::Volts,13.6f); set(StatId::Oil,221);

  // Seed a realistic 5-minute trend for every stat so the Focus view renders a
  // populated graph rather than an empty pane. Trans climbs from a cold start
  // toward its current value and settles — the shape a real warm-up produces.
  HistorySet hist{};
  for (int s = 0; s < HISTORY_LEN; s++) {
    float t = (float)s / (float)(HISTORY_LEN - 1);        // 0 -> 1 across the window
    for (int i = 0; i < STAT_COUNT; i++) {
      float now = gs.g[i].value;
      // Warm-up curve for the temperatures, mild wander for everything else.
      float v = (i == (int)StatId::Trans || i == (int)StatId::Coolant ||
                 i == (int)StatId::Oil   || i == (int)StatId::Egt)
                  ? now * (0.72f + 0.28f * (1.0f - expf(-3.2f * t)))
                  : now * (0.94f + 0.06f * sinf(t * 11.0f));
      hist.ring[i].push(v);
    }
  }

  NavState nav{};
  nav.view = View::Quad;
  nav.rtcValid = true;                       // exercise the status-bar clock
  nav.rtcNow = DateTime{2026, 7, 19, 12, 47, 0};

  // Bluetooth icon GRAY (OBD not yet linked): captured before showStatus() links
  // it. At init the connect overlay is hidden and btLabel is gray, so this is the
  // status band the instant before a link comes up. Then link it blue for the rest.
  nav.quadPage = 0; nav.focus = (StatId)readoutAt(0, 0);
  ui::render(gs, nav, Theme::Day, hist, false);
  lv_refr_now(nullptr);
  dumpPpm("statusbar_bt_gray.ppm");
  ui::showStatus(nullptr, Theme::Day);        // OBD linked -> Bluetooth icon blue

  char path[64];
  for (int p = 0; p < readoutPageCount(); p++) {
    nav.quadPage = p;
    nav.focus = (StatId)readoutAt(p, 0);       // encoder cursor on cell 0
    ui::render(gs, nav, Theme::Day, hist, false);
    lv_refr_now(nullptr);
    snprintf(path, sizeof path, "page%d_day.ppm", p);
    dumpPpm(path);
  }
  // --- Status-bar states: BT link icon (blue, linked above) + clock + the
  // four log/SD indicator states, all on the TOW page 0. ---
  nav.quadPage = 0; nav.focus = (StatId)readoutAt(0, 0);
  struct { LogStatus s; const char* f; } logStates[] = {
    { LogStatus::On,     "statusbar_log_on.ppm" },     // green "LOG"  (logging OK)
    { LogStatus::Err,    "statusbar_log_err.ppm" },    // red "LOG"    (write error)
    { LogStatus::NoCard, "statusbar_no_sd.ppm" },      // grey "No SD Card"
    { LogStatus::Off,    "statusbar_log_off.ppm" },    // grey "LOG"   (not logging)
  };
  for (auto& ls : logStates) {
    g_snapLog = ls.s;
    ui::render(gs, nav, Theme::Day, hist, false);
    lv_refr_now(nullptr);
    dumpPpm(ls.f);
  }
  g_snapLog = LogStatus::On;   // restore for the remaining renders

  // Bottom-right cell focused: proves the highlight ring (and the cell itself)
  // fits on-screen below the header band — a top-cell-only cursor hid a
  // bottom-row overflow once.
  nav.quadPage = 0; nav.focus = (StatId)readoutAt(0, 3);
  ui::render(gs, nav, Theme::Day, hist, false);
  lv_refr_now(nullptr);
  dumpPpm("page0_day_focus3.ppm");
  // Focus view on TRANS — covers the trend graph (seeded history above) and the
  // top-right SD corner indicator.
  nav.view = View::Focus; nav.focus = (StatId)readoutAt(0, 0);
  ui::render(gs, nav, Theme::Day, hist, false);
  lv_refr_now(nullptr);
  dumpPpm("focus_day.ppm");

  // --- Alarm-zone trend graph (README figure: docs/images/alarm_zones.png) ---
  // TRANS thresholds are warnHi=240 / critHi=260 (gm_sierra_lz0.cpp). Feed its
  // 5-minute ring a green -> amber -> red ramp so focusChartDrawCb (ui.cpp),
  // which colours each line segment by the zone of its own sample, paints all
  // three alarm colours in one trace instead of the flat-green seeded history.
  {
    HistorySet alarmHist = hist;             // every other stat keeps its seeded trace
    GaugeSet   alarmGs   = gs;
    const float zGreen = 200.0f, zAmber = 245.0f, zRed = 270.0f;
    for (int s = 0; s < HISTORY_LEN; s++) {
      float t = (float)s / (float)(HISTORY_LEN - 1);   // 0 (5m ago) -> 1 (now)
      float v = (t < 0.5f) ? zGreen + (zAmber - zGreen) * (t / 0.5f)
                            : zAmber + (zRed   - zAmber) * ((t - 0.5f) / 0.5f);
      alarmHist.ring[(int)StatId::Trans].push(v);
    }
    // The focus chart only rebuilds its series when the sample clock advances
    // (ui.cpp guards on hist.lastSampleMs). focus_day.ppm above already rendered
    // TRANS at this same clock, so without bumping it the guard skips the rebuild
    // and the chart keeps the flat-green seeded trace — the injected ramp is
    // ignored. Advance the clock so the ramp is drawn and coloured per zone.
    alarmHist.lastSampleMs = hist.lastSampleMs + 1;
    alarmGs.g[(int)StatId::Trans].value = zRed;   // "now" sits in the red zone
    alarmGs.g[(int)StatId::Trans].peak  = zRed;
    nav.view = View::Focus; nav.focus = StatId::Trans;
    ui::render(alarmGs, nav, Theme::Day, alarmHist, false);
    lv_refr_now(nullptr);
    dumpPpm("alarm_zones.ppm");
  }

  // --- Individual tile alarm colours (README figure: warning_tile.png /
  // error_tile.png) — TRANS on the TOW quad page at 250°F (inside the 240-260
  // amber warn band) and 270°F (over the 260 crit red line). Everything else
  // on the page keeps its normal (green) reading for contrast.
  {
    GaugeSet warnGs = gs;
    warnGs.g[(int)StatId::Trans].value = 250; warnGs.g[(int)StatId::Trans].peak = 250;
    nav.view = View::Quad; nav.quadPage = 0; nav.focus = (StatId)readoutAt(0, 0);
    ui::render(warnGs, nav, Theme::Day, hist, false);
    lv_refr_now(nullptr);
    dumpPpm("warning_tile.ppm");

    GaugeSet errGs = gs;
    errGs.g[(int)StatId::Trans].value = 270; errGs.g[(int)StatId::Trans].peak = 270;
    ui::render(errGs, nav, Theme::Day, hist, false);
    lv_refr_now(nullptr);
    dumpPpm("error_tile.ppm");
  }

  nav.view = View::Quad;
  // Night theme sample on TOW
  nav.quadPage = 0; nav.focus = (StatId)readoutAt(0, 0);
  ui::render(gs, nav, Theme::Night, hist, false);
  lv_refr_now(nullptr);
  dumpPpm("page0_night.ppm");
  // Metric-mode samples (Units toggle): TOW/POWER/REGEN/RANGE cover every quantity tag.
  for (int p = 0; p <= 3; p++) {
    nav.quadPage = p; nav.focus = (StatId)readoutAt(p, 0);
    ui::render(gs, nav, Theme::Day, hist, true);
    lv_refr_now(nullptr);
    snprintf(path, sizeof path, "page%d_metric.ppm", p);
    dumpPpm(path);
  }
  // Settings menu (long-press overlay). Dash capabilities: RTC + SD log + OTA,
  // so every row is visible — this is the truck's real menu shape.
  menuSetCaps(/*hasRtc=*/true, /*hasSdLog=*/true, /*hasOta=*/true);
  Settings  settings{};
  {  // Every settings screen with the knob. The same ones by touch are at the end.
    NavState n;
    n.rtcNow = DateTime{2026, 12, 17, 9, 44, 0};
    n.editDt = n.rtcNow; n.editField = 3; n.vehSel = 2; n.tank.sel = 1;
    auto shot = [&](const char* name) {
      for (Theme t : {Theme::Day, Theme::Night}) {
        char f[48];
        snprintf(f, sizeof f, "%s_%s.ppm", name, t == Theme::Day ? "day" : "night");
        ui::showSettings(n, settings, t, "2026-11-20");
        lv_refr_now(nullptr);
        dumpPpm(f);
      }
    };
    menuSetTouch(true);
    n.view = View::Menu;        shot("menu");
    // The knob in the middle and on the last row.
    for (int k = 0; k < 7; k++) menuMove(n.menu, +1);
    n.menuTop = 2; shot("menu_mid");
    n.menu.sel = (uint8_t)MenuItem::Close; n.menuTop = (uint8_t)(menuVisibleCount() - 6); shot("menu_end");
    n.menu.armed = MenuItem::ForgetAdapter; shot("knob_confirm");
    n.menu.armed = MenuItem::COUNT;
    n.view = View::TimeSet;     shot("knob_clock");
    n.view = View::VehiclePick; shot("knob_vehicle");
    n.view = View::TankPick;    shot("knob_tank");
    n.tank.editing = true;      shot("knob_tank_custom");
    n.view = View::AskUpdate;   shot("knob_ask");
    ui::hideSettings();
    menuSetTouch(false);
  }

  // Forget-adapter confirmation overlay.
  ui::showStatus("Adapter forgotten.\nScanning for a new one...", Theme::Day);
  lv_refr_now(nullptr);
  dumpPpm("forget_adapter.ppm");
  ui::showStatus(nullptr, Theme::Day);

  // Cameras and GPS status pages, with an invented position in New York, and an engine alarm over them.
  {
    static GpsView v;
    v.silent = false;
    v.fix.valid = true; v.fix.satsUsed = 9; v.fix.speedMph = 34; v.fix.courseDeg = 87; v.fix.courseValid = true;
    snprintf(v.pos, sizeof v.pos, "40.7100, -74.0100"); snprintf(v.when, sizeof v.when, "Thu 12/17 09:44 EST");
    v.st.fixType = 3; v.st.hdop = 1.1; v.st.altValid = true; v.st.altitudeM = 12; v.st.antenna = AntennaState::Ok;
    v.firstFixS = 41; v.lastFixS = 0; v.rate = 6; v.seq = 1;
    const int gp[] = {44, 0, 41, 0, 27, 38, 0, 17, 33, 46, 22}, bd[] = {39, 28, 0, 35, 19};
    v.st.gps.inView = v.st.gps.count = 11; v.st.beidou.inView = v.st.beidou.count = 5;
    for (int i = 0; i < 11; i++) v.st.gps.sats[i].snr = gp[i];
    for (int i = 0; i < 5; i++) v.st.beidou.sats[i].snr = bd[i];
    ui::setGps(&v);
    auto snap = [&](View vw, Theme t, bool metric, const char* f) {
      v.seq++; nav.view = vw; ui::render(gs, nav, t, hist, metric); lv_refr_now(nullptr); dumpPpm(f); };
    snap(View::GpsStatus, Theme::Day, false, "gps_status_day.ppm");
    snap(View::GpsStatus, Theme::Night, true, "gps_status_night.ppm");
    // Cameras page: invented cameras at {metres, true bearing}, nearest first.
    v.camData = true; v.rangeLabel = "0.5 mi"; v.mode = HeadingMode::TruckUp;
    const CameraHit h[] = {{205, 72, 1}, {390, 131, 1}, {610, 20, 1}, {640, 26, 1}, {742, 285, 1}};
    v.n = buildArrows(h, 5, v.fix.courseDeg, v.arrows, GpsView::kMaxArrows);
    snap(View::Cameras, Theme::Day, false, "cameras_day.ppm");
    snap(View::Cameras, Theme::Night, true, "cameras_night_metric.ppm");
    // An engine alarm must cover both pages: hold TRANS critical past the 4 s hold-off.
    GaugeSet hot = gs; hot.g[(int)StatId::Trans].value = 270;
    ui::suppressAlarms(false);
    for (View vw : {View::GpsStatus, View::Cameras}) {
      nav.view = vw;
      for (int i = 0; i < 1500; i++) { v.seq++; ui::render(hot, nav, Theme::Day, hist, false); }
      if (!ui::alarmShown()) { printf("ALARM NOT SHOWN over a GPS page\n"); return 1; }
      lv_refr_now(nullptr);
      dumpPpm(vw == View::Cameras ? "cameras_alarm.ppm" : "gps_status_alarm.ppm");
    }
    ui::suppressAlarms(true);
    ui::render(gs, nav, Theme::Day, hist, false);
    v.n = 0; snap(View::Cameras, Theme::Day, false, "cameras_none.ppm");
    v.camData = false; snap(View::Cameras, Theme::Day, false, "cameras_nolist.ppm");
    v.fix.valid = false; v.mode = HeadingMode::NorthUp; v.pos[0] = v.when[0] = 0;
    snap(View::Cameras, Theme::Day, false, "cameras_nofix.ppm");
    // The same page over a street map: invented streets, see demo_map.h.
    {
      static DemoMap io;
      static MapStore store(io, malloc);
      static LvMapFont font(lv_font_montserrat_14);
      static MapRenderer rend(store, font, malloc);
      static uint16_t px[MapRenderer::kW * MapRenderer::kH];
      static GpsView::Dot dots[GpsView::kMaxDots];
      static GpsView m;
      m = GpsView();
      m.silent = false; m.camData = true; m.rangeLabel = "0.25 mi"; m.mode = HeadingMode::TruckUp;
      m.fix.valid = true; m.fix.satsUsed = 9;
      snprintf(m.pos, sizeof m.pos, "%.4f, %.4f", DemoMap::kLat, DemoMap::kLon);
      snprintf(m.when, sizeof m.when, "Thu 12/17 09:44 EST");
      MapScene sc; sc.lat = DemoMap::kLat; sc.lon = DemoMap::kLon; sc.headingDeg = 20; sc.mPerPx = 1.6;
      const CameraHit c[] = {{139, 60, 1}, {232, 316, 1}, {345, 176, 1}};
      const uint8_t face[] = {20, 165, 175};                 // degrees / 2 each one faces
      for (size_t i = 0; i < 3; i++) dots[i] = {(float)(c[i].bearingDeg - sc.headingDeg), (float)c[i].distM, 1, {face[i]}};
      auto mapSnap = [&](size_t n, Theme t, const char* f) {
        sc.night = t == Theme::Night;
        if (!rend.draw(sc, px)) { printf("NO MAP DRAWN\n"); exit(1); }
        m.map = px; m.mapW = MapRenderer::kW; m.mapH = MapRenderer::kH; m.mPerPx = sc.mPerPx; m.mapHeading = (float)sc.headingDeg;
        m.warp = warpFor(sc, sc, MapRenderer::kW, MapRenderer::kH, 480, 320);
        m.dots = dots; m.nDots = n; m.n = buildArrows(c, n, sc.headingDeg, m.arrows, GpsView::kMaxArrows);
        m.seq = ++v.seq + 1000;
        ui::setGps(&m); nav.view = View::Cameras;
        ui::render(gs, nav, t, hist, false); lv_refr_now(nullptr); dumpPpm(f);
      };
      mapSnap(3, Theme::Day, "cameras_map_day.ppm");
      mapSnap(3, Theme::Night, "cameras_map_night.ppm");
      mapSnap(0, Theme::Day, "cameras_map_none.ppm");
      ui::setGps(&v);
    }
    nav.view = View::Quad;
  }

  // Boot splash — rendered last so nothing else disturbs the screen it loads.
  ui::showSplash(nav.rtcNow, nav.rtcValid);
  lv_refr_now(nullptr);
  dumpPpm("splash_day.ppm");

  // --- Touch screens, for a gauge with no knob. The alarm checks count for the knob too: same screens.
  {
    ui::hideSplash();
    ui::setKnob(false);
    menuSetGps(true);
    NavState n;
    n.rtcNow = DateTime{2026, 12, 17, 9, 44, 0};
    n.editDt = n.rtcNow; n.editField = 3; n.vehSel = 2; n.tank.sel = 1;
    auto shot = [&](const char* name) {
      ui::render(gs, n, Theme::Day, hist, false);
      for (Theme t : {Theme::Day, Theme::Night}) {
        char f[48];
        snprintf(f, sizeof f, "touch_%s_%s.ppm", name, t == Theme::Day ? "day" : "night");
        ui::showSettings(n, settings, t, "2026-11-20");
        lv_refr_now(nullptr);
        dumpPpm(f);
      }
    };
    shot("gauges");                                       // no cursor box, no overlay
    n.view = View::Menu;        shot("menu");
    n.menuTop = 6;              shot("menu_more");
    n.menu.armed = MenuItem::ForgetAdapter; shot("confirm");
    n.menu.armed = MenuItem::COUNT;
    n.view = View::TimeSet;     shot("clock");
    n.view = View::VehiclePick; shot("vehicle");
    n.view = View::TankPick;    shot("tank");
    n.tank.editing = true;      shot("tank_custom");
    n.view = View::AskUpdate;   shot("ask");
    // An alarm must be on top of every one of them: compare with the alarm alone.
    GaugeSet hot = gs; hot.g[(int)StatId::Trans].value = 270;
    ui::suppressAlarms(false);
    static lv_color_t want[480 * 320];
    bool have = false;
    for (View v : {View::Quad, View::Menu, View::TimeSet, View::VehiclePick, View::TankPick, View::AskUpdate}) {
      n.view = v;
      ui::showSettings(n, settings, Theme::Day, "2026-11-20");
      for (int k = 0; k < 1500; k++) ui::render(hot, n, Theme::Day, hist, false);
      lv_obj_invalidate(lv_layer_top());
      lv_refr_now(nullptr);
      if (!ui::alarmShown()) { printf("ALARM NOT SHOWN over a touch screen\n"); return 1; }
      if (!have) { memcpy(want, fb, sizeof want); have = true; dumpPpm("touch_alarm.ppm"); }
      else if (memcmp(want, fb, sizeof want)) { printf("ALARM COVERED by touch screen %d\n", (int)v); return 1; }
    }
    // The OBD link drops while it shows: main.cpp then draws the status card and does not
    // call render(). The old alarm must go, or the gauge can not be used until a restart.
    n.view = View::Quad;
    for (int k = 0; k < 5; k++) { ui::showSettings(n, settings, Theme::Day, "2026-11-20"); ui::showStatus("Connecting to OBD...", Theme::Day); }
    lv_refr_now(nullptr);
    if (ui::alarmShown() || !memcmp(want, fb, sizeof want)) { printf("OLD ALARM STUCK after the link dropped\n"); return 1; }
  }

  // --- The alarm screen: each level in both themes, a low alarm, several at once, and the
  // widest value the big numerals hold. Every one is held past the 4 s hold-off.
  {
    NavState n;
    ui::setKnob(true);
    ui::showStatus(nullptr, Theme::Day);
    auto shot = [&](const char* f, Theme t, bool metric, std::initializer_list<std::pair<StatId, float>> vals) {
      ui::suppressAlarms(false);
      for (int k = 0; k < 5; k++) ui::render(gs, n, t, hist, metric);          // all clear: re-arms
      GaugeSet hot = gs;
      for (auto& v : vals) hot.g[(int)v.first].value = v.second;
      for (int k = 0; k < 1500; k++) ui::render(hot, n, t, hist, metric);
      if (!ui::alarmShown()) { printf("ALARM NOT SHOWN: %s\n", f); exit(1); }
      lv_refr_now(nullptr);
      dumpPpm(f);
    };
    shot("alarm_warning_day.ppm",    Theme::Day,   false, {{StatId::Trans, 246}});
    shot("alarm_critical_day.ppm",   Theme::Day,   false, {{StatId::Trans, 263}});
    shot("alarm_warning_night.ppm",  Theme::Night, false, {{StatId::Trans, 246}});
    shot("alarm_critical_night.ppm", Theme::Night, false, {{StatId::Trans, 263}});
    shot("alarm_low_metric.ppm",     Theme::Day,   true,  {{StatId::Volts, 10.6f}});
    shot("alarm_several.ppm",        Theme::Day,   false, {{StatId::Trans, 271}, {StatId::Volts, 9.8f}, {StatId::Coolant, 238}, {StatId::Oil, 255}});
    shot("alarm_wide.ppm",           Theme::Night, false, {{StatId::Egt, 1480}});
  }

  printf("wrote %d snapshots\n", readoutPageCount() + 16);
  return 0;
}

// Host millis() for LVGL's custom tick (monotonic fake clock).
extern "C" unsigned long millis(void) { static unsigned long t = 0; return t += 5; }

// Host stub: menu shows SD log status; no SD card on the host.
#include "sd_log.h"
LogStatus logStatus() { return g_snapLog; }
