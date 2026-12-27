// Host tests for src/gps/map_warp.* — moving a drawn map between full redraws.
#include <vector>

#include "check.h"
#include "geo.h"
#include "map_warp.h"

constexpr int PW = 640, PH = 480, SW = 480, SH = 320;

// Where a ground point (metres east/north of the scene) lands on a picture or screen.
static void project(const MapScene& s, double lat, double lon, int w, int h, float& x, float& y) {
  float e, n;
  groundOffset(s.lat, s.lon, lat, lon, e, n);
  const double r = s.headingDeg * 3.14159265358979 / 180;
  x = (float)(w / 2.0 + (e * std::cos(r) - n * std::sin(r)) / s.mPerPx);
  y = (float)(h / 2.0 - (e * std::sin(r) + n * std::cos(r)) / s.mPerPx);
}

int main() {
  {
    float e, n;
    groundOffset(40, -74, 40.01, -73.99, e, n);
    CHECK_NEAR(std::hypot(e, n), geo::distanceM(40, -74, 40.01, -73.99), 5);
    CHECK_NEAR(std::atan2(e, n) * 57.29578, geo::bearingDeg(40, -74, 40.01, -73.99), 0.2);
  }
  MapScene a;
  a.lat = 40; a.lon = -74; a.headingDeg = 30; a.mPerPx = 2;
  {  // the same scene: the middle of the picture, unchanged
    const MapWarp w = warpFor(a, a, PW, PH, SW, SH);
    CHECK_NEAR(w.ax, 1, 1e-6); CHECK_NEAR(w.bx, 0, 1e-6);
    CHECK_NEAR(w.cx, 80, 1e-3); CHECK_NEAR(w.cy, 80, 1e-3);
  }
  {  // moved, turned and zoomed: every ground point must come from where it was drawn
    MapScene b = a;
    b.lat += 0.0004; b.lon -= 0.0003; b.headingDeg = 47; b.mPerPx = 1.7;
    const MapWarp w = warpFor(b, a, PW, PH, SW, SH);
    for (double dl : {-0.0006, 0.0, 0.0008})
      for (double dn : {-0.0007, 0.0002, 0.0009}) {
        float sx, sy, px, py;
        project(b, b.lat + dl, b.lon + dn, SW, SH, sx, sy);
        project(a, b.lat + dl, b.lon + dn, PW, PH, px, py);
        CHECK_NEAR(w.ax * sx + w.bx * sy + w.cx, px, 0.05);
        CHECK_NEAR(w.ay * sx + w.by * sy + w.cy, py, 0.05);
      }
    const WarpGap g = warpGap(b, a);
    CHECK_NEAR(g.deg, 17, 1e-3);
    CHECK_NEAR(g.ratio, 2 / 1.7, 1e-4);
    CHECK_NEAR(g.px, geo::distanceM(a.lat, a.lon, b.lat, b.lon) / 1.7, 0.5);
    MapScene c = a; c.headingDeg = 355; MapScene d = a; d.headingDeg = 5;
    CHECK_NEAR(warpGap(c, d).deg, 10, 1e-3);              // across north
  }
  {  // pixels: exact copy, a shift, a part of the screen, and black outside the picture
    std::vector<uint16_t> pic(PW * PH), scr(SW * SH, 7);
    for (int y = 0; y < PH; ++y) for (int x = 0; x < PW; ++x) pic[y * PW + x] = (uint16_t)(1 + x + y * 91);
    warpBlit(warpFor(a, a, PW, PH, SW, SH), pic.data(), PW, PH, scr.data(), SW, 0, 0, SW - 1, SH - 1);
    CHECK(scr[0] == pic[80 * PW + 80] && scr[SW * SH - 1] == pic[399 * PW + 559] && scr[100 * SW + 33] == pic[180 * PW + 113]);
    MapWarp w; w.cx = -10; w.cy = 470;
    warpBlit(w, pic.data(), PW, PH, scr.data(), SW, 0, 0, SW - 1, SH - 1);
    CHECK(scr[5] == 0 && scr[10] == pic[470 * PW] && scr[9 * SW + 10] == pic[479 * PW] && scr[10 * SW + 10] == 0);
    std::vector<uint16_t> part(20 * 10, 7);
    w = MapWarp{}; w.cx = 80; w.cy = 80;
    warpBlit(w, pic.data(), PW, PH, part.data(), 20, 100, 50, 119, 59);
    CHECK(part[0] == pic[130 * PW + 180] && part[199] == pic[139 * PW + 199]);
    w.ax = 0; w.bx = -1; w.cx = 400; w.ay = 1; w.by = 0; w.cy = 0;   // quarter turn, never outside the buffer
    warpBlit(w, pic.data(), PW, PH, scr.data(), SW, 0, 0, SW - 1, SH - 1);
    CHECK(scr[0] == pic[400] && scr[1] == pic[PW + 400] && scr[SW] == pic[399]);
  }
  TEST_MAIN_END();
}
