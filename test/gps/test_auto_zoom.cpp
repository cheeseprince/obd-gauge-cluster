// Host tests for src/gps/auto_zoom.* — the map scale follows the cameras.
#include "auto_zoom.h"
#include "check.h"

static double px(double m, double mpp) { return m / mpp; }

int main() {
  const double mile = 1609.344;
  {  // the range setting alone sets the scale only when there is nothing to look at
    CHECK_NEAR(AutoZoom::target(nullptr, 0, mile), mile / 125, 1e-9);
    const CameraHit one[] = {{200, 0, 1}};
    CHECK_NEAR(AutoZoom::target(one, 1, mile), 200 / 125.0, 1e-9);
    CHECK_NEAR(AutoZoom::target(one, 1, mile / 4), 200 / 125.0, 1e-9);   // same camera, any range: same scale
  }
  {  // cameras at about the same distance are all in view; a much farther one is not waited for
    const CameraHit h[] = {{300, 10, 1}, {340, 90, 1}, {460, 200, 1}, {900, 300, 1}};
    const double z = AutoZoom::target(h, 4, mile);
    CHECK(px(460, z) <= AutoZoom::kFitPx + 1e-9);
    CHECK_NEAR(z, 460 / 125.0, 1e-9);
    const CameraHit close[] = {{15, 0, 1}, {45, 120, 1}};              // two corners of one intersection
    CHECK(px(45, AutoZoom::target(close, 2, mile)) <= AutoZoom::kFitPx + 1e-9);
  }
  {  // never closer than the limit, even on top of the camera
    const CameraHit h[] = {{2, 0, 1}};
    CHECK_NEAR(AutoZoom::target(h, 1, mile), AutoZoom::kMinMPerPx, 1e-9);
  }
  {  // drive past at 25 m/s: in while approaching, out while leaving, camera on screen throughout
    AutoZoom a;
    double prev = 0, closest = 99;
    for (int t = -40; t <= 40; t++) {
      const double d = std::sqrt(25.0 * t * 25.0 * t + 10 * 10);
      const CameraHit h[] = {{d, 0, 1}};
      const double z = a.update(h, 1, mile);
      if (t > -40 && t < -1) CHECK(z <= prev + 1e-9);
      if (t > 3) CHECK(z >= prev - 1e-9);
      if (t > -40) CHECK(z / prev <= AutoZoom::kOutStep + 1e-9 && prev / z <= AutoZoom::kInStep + 1e-9);
      CHECK(px(d, z) < 160 || (t > 0 && t < 5));                        // 160 = screen edge ahead
      if (z < closest) closest = z;
      prev = z;
    }
    CHECK(closest < 0.8);
  }
  {  // parked with GPS jitter: the scale holds still
    AutoZoom a;
    CameraHit h[] = {{200, 0, 1}};
    const double z = a.update(h, 1, mile);
    h[0].distM = 206; CHECK(a.update(h, 1, mile) == z);
    h[0].distM = 195; CHECK(a.update(h, 1, mile) == z);
  }
  {  // the last camera drops out of range: back out step by step to the whole range
    AutoZoom a;
    const CameraHit h[] = {{50, 0, 1}};
    double z = a.update(h, 1, mile);
    const double z1 = a.update(nullptr, 0, mile);
    CHECK_NEAR(z1, z * 2, 1e-9);
    for (int i = 0; i < 10; i++) z = a.update(nullptr, 0, mile);
    CHECK_NEAR(z, mile / 125, mile / 125 * 0.06);
    a.reset();
    CHECK_NEAR(a.update(h, 1, mile), AutoZoom::kMinMPerPx, 1e-9);        // reset: jump
  }
  TEST_MAIN_END();
}
