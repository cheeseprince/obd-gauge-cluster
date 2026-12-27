#pragma once
#include <cstdint>

// touch_layout.h — where everything is on the touch screens (gauge with no knob).
// ui.cpp draws from this and touch_nav.cpp hit-tests against it, so what you see
// and what you press cannot drift apart. Host-tested in test/test_touch_layout.cpp.

struct TRect {
  int16_t x, y, w, h;
  constexpr bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

namespace tl {

// Lists (settings, fuel tank, vehicle): header, six rows, footer = 320 px.
constexpr int kRowH = 40, kRows = 6, kHeadH = 40;
constexpr TRect kClose{420, 0, 60, 40};
constexpr TRect kUp{0, 280, 115, 40}, kDown{125, 280, 115, 40};
constexpr TRect kSelect{250, 280, 230, 40};                // vehicle list only
constexpr TRect row(int i) { return {0, (int16_t)(kHeadH + i * kRowH), 480, kRowH}; }
int rowAt(int x, int y);                                   // 0..kRows-1, -1 = not a row

// Questions and editors: No/Yes, Not now/Update, Cancel/Save. Never with a list.
constexpr TRect kLeftBtn{20, 260, 210, 50}, kRightBtn{250, 260, 210, 50};
constexpr TRect kMinus{20, 180, 210, 60}, kPlus{250, 180, 210, 60};

// Clock editor: 0 = year, 1 = month, 2 = day, 3 = hour, 4 = minute.
constexpr TRect kClockField[5] = {{10, 70, 130, 80}, {150, 70, 75, 80}, {235, 70, 75, 80}, {320, 70, 75, 80}, {400, 70, 75, 80}};

// Gauge page: the four tiles as buildQuad() lays them out under the 24 px header.
constexpr TRect kCell[4] = {{2, 28, 236, 144}, {242, 28, 236, 144}, {2, 176, 236, 144}, {242, 176, 236, 144}};
int cellAt(int x, int y);                                  // 0..3, -1 = header or a gap

}  // namespace tl
