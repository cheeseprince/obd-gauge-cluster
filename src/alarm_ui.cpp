// alarm_ui.cpp - see alarm_ui.h. One object on lv_layer_top() that paints itself.
#include "alarm_ui.h"

#include <lvgl.h>

#include <cstring>

extern const lv_font_t alarm_digits;   // alarm_font.cpp

namespace {

lv_obj_t* g_body = nullptr;
AlarmScreen g_s;                       // what is on the screen
bool g_shown = false;

constexpr int kLeft = 20, kRight = kLeft + alarmui::kBarW;
constexpr int kBarY = 204, kBarH = 26;

lv_color_t field() {
  if (g_s.night) return lv_color_hex(g_s.critical ? 0x5A0008 : 0x2B1800);
  return lv_color_hex(g_s.critical ? 0xCC0018 : 0xFFB000);
}
lv_color_t ink() {
  if (g_s.night) return lv_color_hex(g_s.critical ? 0xFFB4A8 : 0xFF9A1A);
  return lv_color_hex(g_s.critical ? 0xFFFFFF : 0x000000);
}

int width(const char* s, const lv_font_t* f) {
  lv_point_t z;
  lv_txt_get_size(&z, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return z.x;
}

// Text with its top at y. Returns the x where it ends.
int text(lv_draw_ctx_t* ctx, const char* s, int x, int y, const lv_font_t* f, bool right = false) {
  if (!s[0]) return x;
  const int w = width(s, f);
  if (right) x -= w;
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.font = f;
  d.color = ink();
  const lv_area_t a = {(lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + w), (lv_coord_t)(y + f->line_height)};
  lv_draw_label(ctx, &d, &a, s, nullptr);
  return x + w;
}

void box(lv_draw_ctx_t* ctx, int x, int y, int w, int h, lv_color_t c) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = c;
  const lv_area_t a = {(lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + w - 1), (lv_coord_t)(y + h - 1)};
  lv_draw_rect(ctx, &d, &a);
}

void draw(lv_event_t* e) {
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  const lv_font_t *big = &lv_font_montserrat_28, *mid = &lv_font_montserrat_20;

  text(ctx, g_s.name, kLeft, 12, big);
  text(ctx, g_s.critical ? "Critical" : "Warning", kRight, 12, big, true);

  // A value too wide for the big numerals (five digits) falls back to the 48 px font.
  const lv_font_t* unitFont = &lv_font_montserrat_48;
  const bool fits = width(g_s.value, &alarm_digits) + 10 + width(g_s.unit, unitFont) <= alarmui::kBarW;
  const int end = fits ? text(ctx, g_s.value, kLeft - 4, 58, &alarm_digits)   // -4: the digits' own margin
                       : text(ctx, g_s.value, kLeft, 100, &lv_font_montserrat_48);
  text(ctx, g_s.unit, end + 10, fits ? 52 : 100, unitFont);

  if (g_s.bar) {
    box(ctx, kLeft, kBarY, alarmui::kBarW, kBarH, ink());                       // outline
    box(ctx, kLeft + 3, kBarY + 3, alarmui::kBarW - 6, kBarH - 6, field());
    if (g_s.fill > 0) box(ctx, kLeft, kBarY, g_s.fill, kBarH, ink());
    for (int i = 0; i < g_s.nLimits; i++) {
      const int x = kLeft + g_s.limit[i].x;
      // The mark crosses the bar in whichever colour shows, then drops to its label.
      box(ctx, x - 1, kBarY, 3, kBarH, x <= kLeft + g_s.fill ? field() : ink());
      box(ctx, x - 1, kBarY + kBarH, 3, 8, ink());
      text(ctx, g_s.limit[i].text, x - 1, kBarY + kBarH + 9, mid);
    }
  }

  // With other alarms their line goes above the hint; without, the hint stands alone.
  text(ctx, g_s.others, kLeft, 266, mid);
  text(ctx, g_s.knob ? "Press or tap to dismiss" : "Tap to dismiss", kLeft, 293, &lv_font_montserrat_18);
}

}  // namespace

namespace alarmui {

void build() {
  g_body = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g_body);
  lv_obj_set_size(g_body, 480, 320);
  lv_obj_set_style_bg_opa(g_body, LV_OPA_COVER, 0);
  lv_obj_clear_flag(g_body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(g_body, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(g_body, draw, LV_EVENT_DRAW_MAIN_END, nullptr);
}

void show(const AlarmScreen& s) {
  if (!g_shown || memcmp(&s, &g_s, sizeof s)) {
    memcpy(&g_s, &s, sizeof s);
    lv_obj_set_style_bg_color(g_body, field(), 0);
    lv_obj_invalidate(g_body);
  }
  if (!g_shown) lv_obj_clear_flag(g_body, LV_OBJ_FLAG_HIDDEN);
  g_shown = true;
  // Above the settings screens too: a press or a tap dismisses it, so it must be seen.
  // Only when it is not already on top: moving it redraws the whole screen.
  if (lv_obj_get_index(g_body) != (int)lv_obj_get_child_cnt(lv_layer_top()) - 1) lv_obj_move_foreground(g_body);
}

void hide() {
  if (!g_shown) return;
  g_shown = false;
  lv_obj_add_flag(g_body, LV_OBJ_FLAG_HIDDEN);
}

int otherWidth(const char* s) { return width(s, &lv_font_montserrat_20); }

}  // namespace alarmui
