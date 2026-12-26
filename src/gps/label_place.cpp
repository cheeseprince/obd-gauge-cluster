// label_place.cpp — see label_place.h.
#include "label_place.h"

namespace {

LabelRect onScreen(LabelRect r) {
  constexpr int16_t kW = 480, kH = 320;
  if (r.x < 0) r.x = 0;
  if (r.y < 0) r.y = 0;
  if (r.x + r.w > kW) r.x = static_cast<int16_t>(kW - r.w);
  if (r.y + r.h > kH) r.y = static_cast<int16_t>(kH - r.h);
  return r;
}

bool overlaps(const LabelRect& a, const LabelRect& b) {
  return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

bool isFree(const LabelRect& r, const LabelRect* placed, size_t n) {
  for (size_t i = 0; i < n; ++i)
    if (overlaps(r, placed[i])) return false;
  return true;
}

}  // namespace

bool placeLabel(LabelRect want, float slideDx, float slideDy, const LabelRect* placed, size_t n,
                LabelRect& out) {
  want = onScreen(want);
  if (isFree(want, placed, n)) { out = want; return true; }
  // 1) Small moves ACROSS the arrow: the label stays beyond the tip and next to
  //    its own arrow, instead of covering the arrowhead.
  for (int k = 1; k <= 9; ++k) {
    for (int sign = -1; sign <= 1; sign += 2) {
      LabelRect c = want;
      c.x = static_cast<int16_t>(want.x - slideDy * 8 * k * sign);
      c.y = static_cast<int16_t>(want.y + slideDx * 8 * k * sign);
      c = onScreen(c);
      if (isFree(c, placed, n)) { out = c; return true; }
    }
  }
  // 2) Slide back along the arrow towards the truck.
  for (int k = 1; k <= 12; ++k) {
    LabelRect c = want;
    c.x = static_cast<int16_t>(want.x + slideDx * 8 * k);
    c.y = static_cast<int16_t>(want.y + slideDy * 8 * k);
    c = onScreen(c);
    if (isFree(c, placed, n)) { out = c; return true; }
  }
  // 3) Small vertical nudges around the preferred spot.
  for (int j = 1; j <= 4; ++j) {
    for (int sign = -1; sign <= 1; sign += 2) {
      LabelRect c = want;
      c.y = static_cast<int16_t>(want.y + sign * j * (want.h + 2));
      c = onScreen(c);
      if (isFree(c, placed, n)) { out = c; return true; }
    }
  }
  return false;
}
