// gps_ui.cpp — see gps_ui.h.
//
// One full-screen object that paints itself in its draw callback from a copy of
// the GpsView. It is redrawn only when something changed, about once a second.
#include "gps_ui.h"

#include <lvgl.h>

#include <cstdio>

namespace {

constexpr int kW = 480, kH = 320;
lv_obj_t *g_screen = nullptr, *g_body = nullptr;
GpsView g_v;             // what is being drawn
bool g_night = false, g_metric = false;

// Day matches the gauges' green/amber/red; night keeps to amber and red.
lv_color_t fg()   { return g_night ? lv_color_hex(0xFF7A00) : lv_color_white(); }
lv_color_t good() { return g_night ? lv_color_hex(0xFF7A00) : lv_color_hex(0x33CC55); }
lv_color_t warn() { return lv_color_hex(0xFFB000); }
lv_color_t bad()  { return g_night ? lv_color_hex(0xFF2020) : lv_color_hex(0xFF3030); }

enum HAlign { kLeft, kCentre, kRight };

lv_point_t measure(const char* s, const lv_font_t* f) {
  lv_point_t p;
  lv_txt_get_size(&p, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p;
}

// Text with its top edge at y, aligned about x.
void text(lv_draw_ctx_t* ctx, const char* s, int x, int y, const lv_font_t* f, lv_color_t c, HAlign a = kLeft) {
  if (!s[0]) return;
  const lv_point_t sz = measure(s, f);
  const int x0 = a == kLeft ? x : a == kCentre ? x - sz.x / 2 : x - sz.x;
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.font = f;
  d.color = c;
  lv_area_t area = {(lv_coord_t)x0, (lv_coord_t)y, (lv_coord_t)(x0 + sz.x), (lv_coord_t)(y + sz.y)};
  lv_draw_label(ctx, &d, &area, s, nullptr);
}

void rect(lv_draw_ctx_t* ctx, int x, int y, int w, int h, lv_color_t c, int radius = 0, bool outline = false) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = radius;
  if (outline) { d.bg_opa = LV_OPA_TRANSP; d.border_color = c; d.border_width = 1; }
  else d.bg_color = c;
  lv_area_t a = {(lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + w - 1), (lv_coord_t)(y + h - 1)};
  lv_draw_rect(ctx, &d, &a);
}

// Signal bars: strong (30 dB-Hz and up), medium (20s), weak; an outline = in view, not tracked.
void bars(lv_draw_ctx_t* ctx, int y, const char* name, const ConstellationView& v) {
  constexpr int kX0 = 140, kBarW = 16, kGap = 4, kMaxH = 40;
  char b[24];
  snprintf(b, sizeof b, "%s (%u)", name, v.inView);
  text(ctx, b, 14, y + 12, &lv_font_montserrat_20, fg());
  for (int i = 0; i < v.count; ++i) {
    const int x = kX0 + i * (kBarW + kGap), snr = v.sats[i].snr;
    if (!snr) { rect(ctx, x, y + kMaxH - 5, kBarW, 5, fg(), 0, true); continue; }
    const int h = snr >= 50 ? kMaxH : snr * kMaxH / 50;
    rect(ctx, x, y + kMaxH - h, kBarW, h, snr >= 30 ? good() : snr >= 20 ? warn() : bad());
  }
}

void drawStatus(lv_event_t* e) {
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  const lv_font_t *mid = &lv_font_montserrat_20, *small = &lv_font_montserrat_14;
  const bool live = g_v.fix.valid && !g_v.silent;
  char b[96];
  text(ctx, "GPS STATUS", 14, 8, &lv_font_montserrat_28, fg());
  text(ctx, "press to go back", kW - 14, 18, small, fg(), kRight);

  if (g_v.silent) {
    text(ctx, "No GPS data. Check the GPS cable.", 14, 52, mid, bad());
    return;
  }
  static const char* kFix[] = {"--", "none", "2D", "3D"};
  const int ft = live && g_v.st.fixType >= 0 && g_v.st.fixType <= 3 ? g_v.st.fixType : 1;
  if (live) snprintf(b, sizeof b, "Fix: %s    Sats used: %d    HDOP: %.1f", kFix[ft], g_v.fix.satsUsed, g_v.st.hdop);
  else snprintf(b, sizeof b, "Fix: none    Waiting for satellites...");
  text(ctx, b, 14, 50, mid, live ? good() : warn());

  if (live && g_v.st.altValid)
    snprintf(b, sizeof b, "%s    Alt %.0f %s", g_v.pos, g_metric ? g_v.st.altitudeM : g_v.st.altitudeM * 3.28084,
             g_metric ? "m" : "ft");
  else snprintf(b, sizeof b, "%s", g_v.pos[0] ? g_v.pos : "Position: --");
  text(ctx, b, 14, 76, mid, fg());

  if (live && g_v.fix.courseValid)
    snprintf(b, sizeof b, "%.0f %s   heading %03.0f   %s", g_metric ? g_v.fix.speedMph * 1.609344 : g_v.fix.speedMph,
             g_metric ? "km/h" : "mph", g_v.fix.courseDeg, g_v.when);
  else snprintf(b, sizeof b, "%s", g_v.when[0] ? g_v.when : "Time: --");
  text(ctx, b, 14, 102, mid, fg());

  char first[16] = "--", last[16] = "never";
  if (g_v.firstFixS >= 0) snprintf(first, sizeof first, "%ld s", (long)g_v.firstFixS);
  if (g_v.lastFixS >= 0) snprintf(last, sizeof last, "%ld s ago", (long)g_v.lastFixS);
  snprintf(b, sizeof b, "First fix: %s    Last fix: %s", first, last);
  text(ctx, b, 14, 128, mid, fg());

  static const char* kAnt[] = {"--", "OK", "NOT CONNECTED", "SHORTED"};
  const AntennaState an = g_v.st.antenna;
  snprintf(b, sizeof b, "Antenna: %s", kAnt[(int)an]);
  text(ctx, b, 14, 154, mid, an == AntennaState::Ok ? good() : an == AntennaState::Unknown ? fg() : bad());

  bars(ctx, 184, "GPS", g_v.st.gps);
  bars(ctx, 236, "BeiDou", g_v.st.beidou);

  snprintf(b, sizeof b, "Messages: %.0f/s    Errors: %lu", g_v.rate, (unsigned long)g_v.st.checksumErrors);
  text(ctx, b, 14, 294, small, fg());
  text(ctx, "Time zones (c) OpenStreetMap", kW - 14, 294, small, fg(), kRight);   // ODbL credit
}

}  // namespace

namespace gpsui {

void build() {
  g_screen = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(g_screen, lv_color_black(), 0);
  lv_obj_clear_flag(g_screen, LV_OBJ_FLAG_SCROLLABLE);
  g_body = lv_obj_create(g_screen);
  lv_obj_remove_style_all(g_body);
  lv_obj_set_size(g_body, kW, kH);
  lv_obj_clear_flag(g_body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(g_body, drawStatus, LV_EVENT_DRAW_MAIN, nullptr);
}

void renderStatus(const GpsView& v, bool night, bool metric) {
  const bool loaded = lv_scr_act() == g_screen;
  if (loaded && v.seq == g_v.seq && night == g_night && metric == g_metric) return;
  g_v = v;
  g_night = night;
  g_metric = metric;
  if (!loaded) lv_scr_load(g_screen);
  lv_obj_invalidate(g_body);
}

}  // namespace gpsui
