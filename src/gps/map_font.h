// map_font.h — street-name glyphs from an LVGL font, for map_render.h.
//
// The map is drawn outside the LVGL task. LVGL's font code only reads constant
// data, except for a one-entry lookup cache inside the font descriptor. This
// class works on its own copy of the descriptor with its own cache, so the two
// tasks never touch the same memory. Built-in fonts only (4 bpp, uncompressed).
#pragma once
#include <lvgl.h>

#include "map_render.h"

class LvMapFont : public MapFont {
 public:
  explicit LvMapFont(const lv_font_t& src) : font_(src), dsc_(*static_cast<const lv_font_fmt_txt_dsc_t*>(src.dsc)) {
    dsc_.cache = &cache_;
    font_.dsc = &dsc_;
    font_.fallback = nullptr;
  }
  bool glyph(char c, char next, MapGlyph& g) override {
    lv_font_glyph_dsc_t d;
    if (!lv_font_get_glyph_dsc_fmt_txt(&font_, &d, (uint8_t)c, (uint8_t)next)) return false;
    g.adv = d.adv_w;
    g.w = d.box_w;
    g.h = d.box_h;
    g.x = d.ofs_x;
    g.y = (font_.line_height - font_.base_line) - d.box_h - d.ofs_y;
    g.bits = d.box_w && d.bpp == 4 ? lv_font_get_bitmap_fmt_txt(&font_, (uint8_t)c) : nullptr;
    return true;
  }
  int height() const override { return font_.line_height; }

 private:
  lv_font_t font_;
  lv_font_fmt_txt_dsc_t dsc_;
  lv_font_fmt_txt_glyph_cache_t cache_ = {};
};
