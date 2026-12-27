// Host tests for src/gps/arrows.* — screen angle, 15-degree clustering, width.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "arrows.h"
#include "camera_db.h"
#include "check.h"
#include "heading.h"

static CameraHit hit(double distM, double bearing, uint8_t brand = 1) {
  return CameraHit{distM, bearing, brand};
}

int main() {
  const double R = 402.3;  // 0.25 mi
  Arrow a[16];

  {  // ahead_is_up
    CameraHit h[] = {hit(200, 10)};
    CHECK(buildArrows(h, 1, 10.0, a, 16) == 1);
    CHECK_NEAR(a[0].screenDeg, 0.0, 1e-9);
  }
  {  // behind_is_down
    CameraHit h[] = {hit(200, 190)};
    buildArrows(h, 1, 10.0, a, 16);
    CHECK_NEAR(a[0].screenDeg, 180.0, 1e-9);
  }
  {  // cluster_merges_across_north (355 and 5 are 10 degrees apart)
    CameraHit h[] = {hit(100, 355), hit(150, 5)};
    CHECK(buildArrows(h, 2, 0.0, a, 16) == 1);
    CHECK(a[0].count == 2);
  }
  {  // no_merge_at_20_deg
    CameraHit h[] = {hit(100, 0), hit(150, 20)};
    CHECK(buildArrows(h, 2, 0.0, a, 16) == 2);
  }
  {  // cluster_keeps_nearest (hits arrive nearest-first, as CameraDb returns them)
    CameraHit h[] = {hit(80, 40, 3), hit(120, 50, 7), hit(300, 45, 9)};
    CHECK(buildArrows(h, 3, 0.0, a, 16) == 1);
    CHECK(a[0].count == 3);
    CHECK_NEAR(a[0].distM, 80.0, 1e-9);
    CHECK(a[0].brand == 3);
    CHECK_NEAR(a[0].screenDeg, 40.0, 1e-9);
  }
  {  // width depends on distance only, not the range setting: at the 1 mi setting a
     // camera 0.4 mi away is thin (seen on a desk: wide far arrows blobbed together)
    CameraHit h[] = {hit(0.4 * 1609.344, 0)};
    buildArrows(h, 1, 0.0, a, 16);
    CHECK(a[0].widthPx == kArrowMinW);
    CHECK(kArrowThinM > 402.0 && kArrowThinM < 403.0);  // thin from 0.25 mi out
  }
  {  // width_min_at_0.25mi / width_max_at_50ft
    CameraHit h1[] = {hit(R, 0)};
    buildArrows(h1, 1, 0.0, a, 16);
    CHECK(a[0].widthPx == kArrowMinW);
    CameraHit h2[] = {hit(15.0, 0)};
    buildArrows(h2, 1, 0.0, a, 16);
    CHECK(a[0].widthPx == kArrowMaxW);
    CHECK(kArrowMinW == 6);
    CHECK(kArrowMaxW == 40);
  }
  {  // width grows as distance shrinks
    CameraHit far[] = {hit(300, 0)}, near[] = {hit(100, 0)};
    buildArrows(far, 1, 0.0, a, 16);
    const int wFar = a[0].widthPx;
    buildArrows(near, 1, 0.0, a, 16);
    CHECK(a[0].widthPx > wFar);
  }
  {  // zero_distance_is_safe
    CameraHit h[] = {hit(0.0, 0.0)};
    buildArrows(h, 1, 123.0, a, 16);
    CHECK(a[0].widthPx == kArrowMaxW);
    CHECK(a[0].screenDeg >= 0.0 && a[0].screenDeg < 360.0);
  }
  {  // maxOut caps the number of arrows
    CameraHit h[] = {hit(10, 0), hit(20, 90), hit(30, 180), hit(40, 270)};
    CHECK(buildArrows(h, 4, 0.0, a, 2) == 2);
  }

  // arrowsForFix with the real fixture database.
  std::vector<uint8_t> bin;
  if (FILE* f = std::fopen("fixtures/cams_small.bin", "rb")) {
    int c;
    while ((c = std::fgetc(f)) != EOF) bin.push_back(static_cast<uint8_t>(c));
    std::fclose(f);
  }
  CameraDb db;
  CHECK(db.open(bin.data(), bin.size()));
  HeadingTracker heading;
  GpsFix fix;
  fix.lat = 40.002;
  fix.lon = -73.990;
  {  // no_fix_produces_no_arrows
    fix.valid = false;
    CHECK(arrowsForFix(fix, db, heading, R, a, 16) == 0);
  }
  {  // with a fix: #5 at ~321 deg, #1 N, #2 E, #3 S — all > 15 deg apart, so 4 arrows
    fix.valid = true;
    const size_t n = arrowsForFix(fix, db, heading, R, a, 16);
    CHECK(n == 4);
    CHECK_NEAR(a[0].screenDeg, 321.0, 2.0);  // nearest first, NORTH UP (heading 0)
  }
  TEST_MAIN_END();
}
