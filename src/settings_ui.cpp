// settings_ui.cpp — see settings_ui.h.
#include "settings_ui.h"

#include <lvgl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif

#include "touch_layout.h"

namespace {

lv_obj_t* g_body = nullptr;
SettingsScreen* g_s = nullptr;         // what is on the screen

// Day: white. Night: amber, like everything else on the gauge.
lv_color_t fg()     { return g_s->night ? lv_color_hex(0xFF7A00) : lv_color_white(); }
lv_color_t dim()    { return g_s->night ? lv_color_hex(0xB35400) : lv_color_hex(0xAAAAAA); }
lv_color_t panel()  { return g_s->night ? lv_color_hex(0x1C0E00) : lv_color_hex(0x262626); }
lv_color_t accent() { return g_s->night ? lv_color_hex(0x5A2A00) : lv_color_hex(0x0A4C8A); }

enum HAlign { kLeft, kCentre, kRight };

// Text centred vertically on y. '\n' starts a new line.
void text(lv_draw_ctx_t* ctx, const char* s, int x, int y, const lv_font_t* f, lv_color_t c, HAlign a = kLeft) {
  if (!s[0]) return;
  lv_point_t z;
  lv_txt_get_size(&z, s, f, 0, 4, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  const int x0 = a == kLeft ? x : a == kCentre ? x - z.x / 2 : x - z.x, y0 = y - z.y / 2;
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.font = f;
  d.color = c;
  d.line_space = 4;
  d.align = a == kCentre ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
  const lv_area_t area = {(lv_coord_t)x0, (lv_coord_t)y0, (lv_coord_t)(x0 + z.x), (lv_coord_t)(y0 + z.y)};
  lv_draw_label(ctx, &d, &area, s, nullptr);
}

void box(lv_draw_ctx_t* ctx, const TRect& r, lv_color_t c, int inset, int radius) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = c;
  d.radius = (lv_coord_t)radius;
  const lv_area_t a = {(lv_coord_t)(r.x + inset), (lv_coord_t)(r.y + inset), (lv_coord_t)(r.x + r.w - 1 - inset),
                       (lv_coord_t)(r.y + r.h - 1 - inset)};
  lv_draw_rect(ctx, &d, &a);
}

void button(lv_draw_ctx_t* ctx, const TRect& r, const char* s, bool main = false, bool on = true,
            const lv_font_t* f = &lv_font_montserrat_20) {
  box(ctx, r, main ? accent() : panel(), 2, 8);
  text(ctx, s, r.x + r.w / 2, r.y + r.h / 2, f, on ? fg() : lv_color_hex(0x505050), kCentre);
}

void draw(lv_event_t* e) {
  lv_draw_ctx_t* ctx = lv_event_get_draw_ctx(e);
  const lv_font_t *mid = &lv_font_montserrat_20, *big = &lv_font_montserrat_28;
  text(ctx, g_s->title, 14, tl::kHeadH / 2, mid, dim());

  const lv_font_t* small = &lv_font_montserrat_14;
  const bool knob = g_s->knob;

  if (g_s->kind == SettingsScreen::List) {
    const int shown = knob ? SettingsScreen::kMaxRows : tl::kRows;
    const bool scrolls = g_s->total > shown;
    if (knob) text(ctx, g_s->hint, 460, tl::kHeadH / 2, small, dim(), kRight);
    else      button(ctx, tl::kClose, LV_SYMBOL_CLOSE);
    for (int i = 0; i < g_s->n; i++) {
      const TRect r = tl::row(i);
      const int y = r.y + r.h / 2;
      // The knob's highlight stops short of the scroll bar.
      if (g_s->rows[i].marked) box(ctx, {r.x, r.y, (int16_t)(r.w - (knob ? 10 : 0)), r.h}, accent(), 1, 6);
      else box(ctx, {(int16_t)(r.x + 14), (int16_t)(r.y + r.h - 1), (int16_t)(r.w - 28), 1}, panel(), 0, 0);
      text(ctx, g_s->rows[i].name, 20, y, mid, fg());
      text(ctx, g_s->rows[i].val, 460, y, mid, fg(), kRight);
    }
    if (knob && scrolls) {                                  // where in the list we are
      const int h = 320 - tl::kHeadH, bar = h * shown / g_s->total;
      box(ctx, {474, tl::kHeadH, 4, (int16_t)h}, panel(), 0, 2);
      box(ctx, {474, (int16_t)(tl::kHeadH + h * g_s->top / g_s->total), 4, (int16_t)bar}, dim(), 0, 2);
    }
    if (!knob && scrolls) {
      button(ctx, tl::kUp, LV_SYMBOL_UP, false, g_s->top > 0);
      button(ctx, tl::kDown, LV_SYMBOL_DOWN, false, g_s->top + shown < g_s->total);
    }
    if (g_s->select) button(ctx, tl::kSelect, "Select + restart", true);
    return;
  }

  if (g_s->kind == SettingsScreen::Question) {
    button(ctx, tl::kLeftBtn, g_s->left, !g_s->pickRight);
    button(ctx, tl::kRightBtn, g_s->right, g_s->pickRight);
    text(ctx, g_s->text, 240, 135, mid, fg(), kCentre);
    text(ctx, g_s->hint, 240, 232, small, dim(), kCentre);
    return;
  }
  if (knob) {
    text(ctx, g_s->hint, 240, 230, small, dim(), kCentre);
  } else {
    button(ctx, tl::kLeftBtn, g_s->left);
    button(ctx, tl::kRightBtn, g_s->right, true);
    button(ctx, tl::kMinus, LV_SYMBOL_MINUS, false, true, big);
    button(ctx, tl::kPlus, LV_SYMBOL_PLUS, false, true, big);
  }
  if (g_s->kind == SettingsScreen::Number) {
    text(ctx, g_s->text, 240, knob ? 150 : 110, &lv_font_montserrat_48, fg(), kCentre);
    return;
  }
  static const char* const kNames[5] = {"Year", "Month", "Day", "Hour", "Minute"};
  for (int i = 0; i < 5; i++) {
    const TRect& r = tl::kClockField[i];
    char v[8];
    snprintf(v, sizeof v, i ? "%02u" : "%04u", (unsigned)g_s->clock[i]);
    text(ctx, kNames[i], r.x + r.w / 2, r.y - 12, &lv_font_montserrat_14, dim(), kCentre);
    box(ctx, r, i == g_s->field ? accent() : panel(), 2, 8);
    text(ctx, v, r.x + r.w / 2, r.y + r.h / 2, big, fg(), kCentre);
  }
}

}  // namespace

namespace settingsui {

void* work(size_t n) {
#ifdef ARDUINO
  return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM);
#else
  return calloc(1, n);
#endif
}

void build() {
  g_s = static_cast<SettingsScreen*>(work(sizeof(SettingsScreen)));
  if (!g_s) return;
  g_body = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g_body);
  lv_obj_set_size(g_body, 480, 320);
  lv_obj_set_style_bg_opa(g_body, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(g_body, lv_color_black(), 0);
  lv_obj_clear_flag(g_body, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(g_body, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(g_body, draw, LV_EVENT_DRAW_MAIN, nullptr);
}

void show(const SettingsScreen& s) {
  if (!g_body) return;                                    // no memory at start-up
  if (memcmp(&s, g_s, sizeof s) == 0) return;            // callers start from a zeroed screen
  memcpy(g_s, &s, sizeof s);
  if (s.kind == SettingsScreen::Hidden) { lv_obj_add_flag(g_body, LV_OBJ_FLAG_HIDDEN); return; }
  lv_obj_clear_flag(g_body, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(g_body);
}

void hide() {
  if (!g_body) return;
  g_s->kind = SettingsScreen::Hidden;
  lv_obj_add_flag(g_body, LV_OBJ_FLAG_HIDDEN);
}

}  // namespace settingsui
