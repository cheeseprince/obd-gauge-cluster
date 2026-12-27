#pragma once
#include <cstddef>
#include <cstdint>

// settings_ui.h — draws the settings screens, for the knob and for touch (LVGL, core 1).
// Rows and buttons sit on the rectangles in touch_layout.h, which touch_nav.cpp hit-tests
// against. One full-screen object on lv_layer_top() that paints itself.
//
// With a knob the chosen row is highlighted, the touch buttons are left out (which makes
// room for a seventh row), and a hint says what turn, press and hold do.

struct SettingsScreen {
  enum Kind : uint8_t { Hidden, List, Question, Clock, Number };
  struct Row { char name[34]; char val[28]; bool marked; };
  static constexpr int kMaxRows = 7;
  Kind kind = Hidden;
  bool night = false, knob = false;
  char title[40] = "";
  char hint[48] = "";               // knob: what turn, press and hold do here
  char text[120] = "";              // Question: what is asked. Number: the value
  Row  rows[kMaxRows] = {};         // List: the rows on the screen
  uint8_t n = 0, top = 0, total = 0;   // how many, the first one's place in the list, and its length
  bool select = false;              // touch: the vehicle list's Select button
  char left[12] = "", right[12] = "";
  bool pickRight = true;            // Question: which answer is highlighted
  uint16_t clock[5] = {};           // Clock: year, month, day, hour, minute
  uint8_t field = 0;
};

namespace settingsui {
void build();
void show(const SettingsScreen& s); // memset it to 0 first: whole structs are compared, to redraw only on change
void hide();
void* work(size_t n);               // zeroed memory in PSRAM: these screens need no internal RAM
}
