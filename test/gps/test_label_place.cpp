// Host tests for src/gps/label_place.* — distance labels never overlap or leave the screen.
#include "check.h"
#include "label_place.h"

int main() {
  {
    LabelRect placed[4] = {};
    size_t n = 0;
    LabelRect r;
    CHECK(placeLabel({440, 100, 60, 16}, -1.0f, 0.0f, placed, n, r));
    CHECK(r.x == 420 && r.y == 100);  // pulled back so x + w <= 480
    placed[n++] = r;
    CHECK(placeLabel({440, 104, 60, 16}, -1.0f, 0.0f, placed, n, r));
    CHECK(!(r.x < 480 && r.x + r.w > 420 && r.y < 116 && r.y + r.h > 100));  // no overlap
    CHECK(r.x >= 0 && r.x + r.w <= 480 && r.y >= 0 && r.y + r.h <= 320);
    placed[n++] = r;
    CHECK(placeLabel({10, 10, 60, 16}, 0.0f, 1.0f, placed, n, r));
    CHECK(r.x == 10 && r.y == 10);
  }
  {  // boxed in: skip the label rather than overlap
    LabelRect placed[160] = {};
    size_t n = 0;
    for (int16_t y = 0; y < 320; y += 16)
      for (int16_t x = 0; x < 480; x += 60) placed[n++] = {x, y, 60, 16};
    LabelRect r;
    CHECK(!placeLabel({200, 100, 60, 16}, 1.0f, 0.0f, placed, n, r));
  }
  {  // near-vertical arrow, preferred spot taken: move SIDEWAYS, not back over the arrow
    LabelRect placed[2] = {{150, 282, 70, 20}, {228, 251, 24, 24}};  // a neighbour's label; this arrow's head
    LabelRect r;
    CHECK(placeLabel({200, 282, 80, 20}, 0.0f, -1.0f, placed, 2, r));
    CHECK(r.y == 282 && r.x >= 220 && r.x <= 228);
  }
  TEST_MAIN_END();
}
