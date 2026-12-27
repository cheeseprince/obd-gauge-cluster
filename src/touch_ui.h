#pragma once
#include <cstdint>

// touch_ui.h — draws the settings screens for a gauge with no knob (LVGL, core 1).
// Rows and buttons sit exactly on the rectangles in touch_layout.h, which touch_nav.cpp
// hit-tests against. One full-screen object on lv_layer_top() that paints itself.

struct TouchScreen {
  enum Kind : uint8_t { Hidden, List, Question, Clock, Number };
  struct Row { char name[34]; char val[28]; bool marked; };
  Kind kind = Hidden;
  bool night = false;
  char title[40] = "";
  char text[120] = "";              // Question: what is asked. Number: the value
  Row  rows[6] = {};                // List
  uint8_t n = 0;
  bool up = false, down = false;    // more rows above / below
  bool select = false;              // the vehicle list's Select button
  char left[12] = "", right[12] = "";
  uint16_t clock[5] = {};           // Clock: year, month, day, hour, minute
  uint8_t field = 0;
};

namespace touchui {
void build();
void show(const TouchScreen& s);    // memset it to 0 first: whole structs are compared, to redraw only on change
void hide();
}
