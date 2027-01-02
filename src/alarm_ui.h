#pragma once
#include <cstdint>

// alarm_ui.h - draws the full-screen alarm (LVGL, core 1). ui.cpp decides when it shows
// and what is in it; a tap or a press dismisses it (encoder_input.cpp).
//
// The whole screen takes the alarm's colour, like a road sign, so the level is clear before
// anything is read: amber with black for a warning, red with white for critical. At night
// both are dark, so that it does not dazzle. Below the value, a bar shows how far past the
// limits it is (alarm_scale.h). It does not blink.
struct AlarmScreen {
  bool night = false, critical = false;
  bool knob = false;                 // say "press" as well as "tap"
  char name[20] = "";
  char value[12] = "";               // digits, '-' and '.' only: all the big font has
  char unit[8] = "";
  bool bar = false;
  int16_t fill = 0;                  // pixels, 0..kBarW
  uint8_t nLimits = 0;
  struct Limit { int16_t x; char text[24]; } limit[2] = {};
  char others[96] = "";              // the other active alarms, "" if none
};

namespace alarmui {
constexpr int kBarW = 440;
void build();
void show(const AlarmScreen& s);     // memset it to 0 first: whole structs are compared, to redraw only on change
void hide();
int  otherWidth(const char* s);      // pixels `s` takes on the line of other alarms; it has kBarW
}
