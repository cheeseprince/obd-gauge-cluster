// Host tests for src/touch_layout.h — buttons are on the screen, big enough and never overlap.
#include <cstdio>
#include <vector>
#include "touch_layout.h"
static int failures = 0;
static void check(bool c, const char* m) { if (!c) { printf("FAIL: %s\n", m); failures++; } }

static bool overlap(const TRect& a, const TRect& b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}
// Everything one screen shows at the same time.
static void screen(const char* name, const std::vector<TRect>& r) {
  for (size_t i = 0; i < r.size(); i++) {
    check(r[i].x >= 0 && r[i].y >= 0 && r[i].x + r[i].w <= 480 && r[i].y + r[i].h <= 320, name);
    check(r[i].w >= 40 && r[i].h >= 40, name);
    for (size_t k = i + 1; k < r.size(); k++) check(!overlap(r[i], r[k]), name);
  }
}

int main() {
  std::vector<TRect> list = {tl::kClose, tl::kUp, tl::kDown};
  for (int i = 0; i < tl::kRows; i++) list.push_back(tl::row(i));
  screen("list", list);
  list.push_back(tl::kSelect);
  screen("vehicle list", list);
  screen("question", {tl::kLeftBtn, tl::kRightBtn});
  screen("custom tank", {tl::kMinus, tl::kPlus, tl::kLeftBtn, tl::kRightBtn});
  std::vector<TRect> clock = {tl::kMinus, tl::kPlus, tl::kLeftBtn, tl::kRightBtn};
  for (const TRect& f : tl::kClockField) clock.push_back(f);
  screen("clock", clock);
  screen("gauges", {tl::kCell[0], tl::kCell[1], tl::kCell[2], tl::kCell[3]});

  for (int i = 0; i < tl::kRows; i++) {
    const TRect r = tl::row(i);
    check(tl::rowAt(r.x, r.y) == i && tl::rowAt(r.x + r.w - 1, r.y) == i &&
          tl::rowAt(r.x, r.y + r.h - 1) == i && tl::rowAt(r.x + r.w - 1, r.y + r.h - 1) == i, "rowAt matches row() at its corners");
  }
  check(tl::rowAt(100, 39) == -1 && tl::rowAt(100, 280) == -1, "header and footer are not rows");
  for (int i = 0; i < 4; i++)
    check(tl::cellAt(tl::kCell[i].x + 118, tl::kCell[i].y + 72) == i, "tile centres");
  check(tl::cellAt(10, 10) == -1 && tl::cellAt(240, 100) == -1, "header and the gap are not tiles");

  printf(failures ? "\n%d FAILED\n" : "\nALL PASS\n", failures);
  return failures ? 1 : 0;
}
