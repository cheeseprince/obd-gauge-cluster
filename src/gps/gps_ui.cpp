// gps_ui.cpp — see gps_ui.h.
//
// Each page is one full-screen object that paints itself in its draw callback from
// a copy of the GpsView. It is redrawn only when something changed, about once a second.
#include "gps_ui.h"

#include <lvgl.h>

#include <cmath>
#include <cstdio>

#include "format.h"
#include "label_place.h"

namespace {

constexpr int kW = 480, kH = 320;
constexpr int CX = kW / 2, CY = kH / 2;   // the truck
constexpr float kShaftStart = 24.0f;      // arrows start just outside the truck
constexpr float kArrowLen = 114.0f;       // centre to arrowhead tip
constexpr float kLabelGap = 18.0f;        // tip to label centre

lv_obj_t *g_camScreen = nullptr, *g_camBody = nullptr;
lv_obj_t *g_stScreen = nullptr, *g_stBody = nullptr;
GpsView g_v;             // what is being drawn
bool g_night = false, g_metric = false;

// Day matches the gauges' green/amber/red; night keeps to amber and red.
lv_color_t fg()   { return g_night ? lv_color_hex(0xFF7A00) : lv_color_white(); }
lv_color_t good() { return g_night ? lv_color_hex(0xFF7A00) : lv_color_hex(0x33CC55); }
lv_color_t warn() { return lv_color_hex(0xFFB000); }
lv_color_t bad()  { return g_night ? lv_color_hex(0xFF2020) : lv_color_hex(0xFF3030); }
lv_color_t farArrow() { return g_night ? lv_color_hex(0xB35400) : lv_color_hex(0xFFA500); }
lv_color_t dim()  { return g_night ? lv_color_hex(0xB35400) : lv_color_hex(0xAAAAAA); }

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

void poly(lv_draw_ctx_t* ctx, const lv_point_t* p, int n, lv_color_t c) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = c;
  lv_draw_polygon(ctx, &d, p, n);
}

lv_point_t pt(float x, float y) { return {(lv_coord_t)lroundf(x), (lv_coord_t)lroundf(y)}; }

// Unit vector for a screen angle (0 = up, clockwise).
void dirFor(double deg, float& dx, float& dy) {
  const float r = (float)(deg * 3.14159265358979 / 180.0);
  dx = sinf(r);
  dy = -cosf(r);
}

void arrow(lv_draw_ctx_t* ctx, const Arrow& a, lv_color_t c) {
  float dx, dy;
  dirFor(a.screenDeg, dx, dy);
  const float px = -dy, py = dx;  // perpendicular
  const float w = a.widthPx * 0.5f;
  const float headLen = 18.0f + w, headHalf = w + 8.0f;
  const float s0x = CX + dx * kShaftStart, s0y = CY + dy * kShaftStart;
  const float s1x = CX + dx * (kArrowLen - headLen), s1y = CY + dy * (kArrowLen - headLen);
  const lv_point_t shaft[4] = {pt(s0x + px * w, s0y + py * w), pt(s1x + px * w, s1y + py * w),
                               pt(s1x - px * w, s1y - py * w), pt(s0x - px * w, s0y - py * w)};
  poly(ctx, shaft, 4, c);
  const lv_point_t head[3] = {pt(CX + dx * kArrowLen, CY + dy * kArrowLen),
                              pt(s1x + px * headHalf, s1y + py * headHalf),
                              pt(s1x - px * headHalf, s1y - py * headHalf)};
  poly(ctx, head, 3, c);
}

void truck(lv_draw_ctx_t* ctx) {
  rect(ctx, CX - 9, CY - 10, 18, 26, fg(), 3);
  const lv_point_t nose[3] = {pt(CX - 9, CY - 9), pt(CX + 8, CY - 9), pt(CX, CY - 20)};
  poly(ctx, nose, 3, fg());
}

void drawCameras(lv_event_t* e) {
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  const lv_font_t *big = &lv_font_montserrat_28, *mid = &lv_font_montserrat_20, *small = &lv_font_montserrat_14;
  const bool live = g_v.fix.valid && !g_v.silent;
  char buf[48];

  // Top corners: orientation and GPS state.
  if (live && g_v.mode == HeadingMode::NorthUp) text(ctx, "NORTH UP", 8, 6, small, warn());
  if (live) snprintf(buf, sizeof buf, "GPS %d sats", g_v.fix.satsUsed);
  else snprintf(buf, sizeof buf, "%s", g_v.silent ? "NO GPS" : "NO FIX");
  text(ctx, buf, kW - 8, 6, small, live ? good() : g_v.silent ? bad() : warn(), kRight);

  // Bottom: the credit the data licence (ODbL) asks for, wherever the locations are
  // shown. Right: position above local time.
  text(ctx, "Cameras: DeFlock and OpenStreetMap", 8, kH - 40, small, dim());
  text(ctx, "(ODbL), via FlockHopper", 8, kH - 22, small, dim());
  text(ctx, g_v.pos, kW - 8, kH - 40, small, fg(), kRight);
  text(ctx, g_v.when, kW - 8, kH - 22, small, fg(), kRight);

  const char *line1 = nullptr, *line2 = "";
  if (g_v.silent)        { line1 = "NO GPS DATA"; line2 = "Check the GPS cable"; }
  else if (!live)        { line1 = "NO GPS FIX"; line2 = "Waiting for satellites..."; }
  else if (!g_v.camData) { line1 = "NO CAMERA LIST"; line2 = "Menu: Update cameras (needs WiFi)"; }
  if (line1) {
    text(ctx, line1, CX, CY - 34, big, warn(), kCentre);
    text(ctx, line2, CX, CY + 6, mid, fg(), kCentre);
    return;  // never draw arrows from a missing or old position
  }

  if (g_v.n == 0) {
    // "Known": the list is made by volunteers and is not complete.
    snprintf(buf, sizeof buf, "No known cameras within %s", g_v.rangeLabel);
    text(ctx, buf, CX, CY + 40, mid, good(), kCentre);
  }
  for (size_t i = g_v.n; i-- > 0;) arrow(ctx, g_v.arrows[i], i == 0 ? bad() : farArrow());   // nearest on top
  truck(ctx);

  // Distance labels, nearest first so it gets the best spot.
  LabelRect placed[2 * GpsView::kMaxArrows + 5] = {};
  size_t np = 0;
  placed[np++] = {0, 0, 96, 24};                          // NORTH UP
  placed[np++] = {380, 0, 100, 24};                       // GPS n sats
  placed[np++] = {0, kH - 42, 280, 42};                   // data credit
  placed[np++] = {316, kH - 42, 164, 42};                 // position and time
  placed[np++] = {CX - 14, CY - 24, 28, 44};              // truck
  for (size_t i = 0; i < g_v.n; ++i) {                    // every arrowhead, so labels stay off them
    float dx, dy;
    dirFor(g_v.arrows[i].screenDeg, dx, dy);
    placed[np++] = {(int16_t)(CX + dx * (kArrowLen - 11) - 11), (int16_t)(CY + dy * (kArrowLen - 11) - 11), 22, 22};
  }
  for (size_t i = 0; i < g_v.n; ++i) {
    const Arrow& a = g_v.arrows[i];
    char dist[16], label[24];
    formatDistance(a.distM, dist, sizeof dist, g_metric);
    if (a.count > 1) snprintf(label, sizeof label, "%s x%d", dist, a.count);
    else snprintf(label, sizeof label, "%s", dist);
    float dx, dy;
    dirFor(a.screenDeg, dx, dy);
    const lv_point_t sz = measure(label, mid);
    const int16_t w = (int16_t)(sz.x + 6), h = 20;
    // Clear the arrow tip even when the label is wide and the arrow points sideways.
    const float reach = kArrowLen + kLabelGap + fabsf(dx) * (w / 2.0f - 12.0f);
    const LabelRect want{(int16_t)(CX + dx * reach - w / 2), (int16_t)(CY + dy * reach - h / 2), w, h};
    LabelRect r;
    if (!placeLabel(want, -dx, -dy, placed, np, r)) continue;
    placed[np++] = r;
    rect(ctx, r.x, r.y, r.w, r.h, lv_color_black());      // keep it readable over an arrow
    text(ctx, label, r.x + 3, r.y - 1, mid, fg());
  }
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

lv_obj_t* makeScreen(lv_obj_t** body, lv_event_cb_t draw) {
  lv_obj_t* s = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  *body = lv_obj_create(s);
  lv_obj_remove_style_all(*body);
  lv_obj_set_size(*body, kW, kH);
  lv_obj_clear_flag(*body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(*body, draw, LV_EVENT_DRAW_MAIN, nullptr);
  return s;
}

// Load the screen if needed; repaint only when the data, theme or units changed.
void show(lv_obj_t* screen, lv_obj_t* body, const GpsView& v, bool night, bool metric) {
  const bool loaded = lv_scr_act() == screen;
  if (loaded && v.seq == g_v.seq && night == g_night && metric == g_metric) return;
  g_v = v;
  g_night = night;
  g_metric = metric;
  if (!loaded) lv_scr_load(screen);
  lv_obj_invalidate(body);
}

}  // namespace

namespace gpsui {

void build() {
  g_camScreen = makeScreen(&g_camBody, drawCameras);
  g_stScreen = makeScreen(&g_stBody, drawStatus);
}

void renderCameras(const GpsView& v, bool night, bool metric) { show(g_camScreen, g_camBody, v, night, metric); }
void renderStatus(const GpsView& v, bool night, bool metric) { show(g_stScreen, g_stBody, v, night, metric); }

}  // namespace gpsui
