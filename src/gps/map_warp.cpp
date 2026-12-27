// map_warp.cpp — see map_warp.h.
#include "map_warp.h"

#include <cmath>
#include <cstring>

namespace { constexpr double kRad = 3.14159265358979 / 180; }

void groundOffset(double fromLat, double fromLon, double toLat, double toLon, float& east, float& north) {
  const double c = std::cos(fromLat * kRad);
  // The same metres per degree as map_render.cpp, so roads and dots agree.
  const double mLat = 111132.95 - 559.85 * (2 * c * c - 1), mLon = 111412.84 * c - 93.5 * (4 * c * c * c - 3 * c);
  east = static_cast<float>((toLon - fromLon) * mLon);
  north = static_cast<float>((toLat - fromLat) * mLat);
}

MapWarp warpFor(const MapScene& now, const MapScene& drawn, int picW, int picH, int scrW, int scrH) {
  float e, n;
  groundOffset(drawn.lat, drawn.lon, now.lat, now.lon, e, n);
  const float h = static_cast<float>(drawn.headingDeg * kRad), d = static_cast<float>((now.headingDeg - drawn.headingDeg) * kRad);
  const float k = static_cast<float>(now.mPerPx / drawn.mPerPx), inv = static_cast<float>(1 / drawn.mPerPx);
  const float right = (e * std::cos(h) - n * std::sin(h)) * inv, ahead = (e * std::sin(h) + n * std::cos(h)) * inv;
  MapWarp w;
  w.ax = k * std::cos(d); w.bx = -k * std::sin(d);
  w.ay = k * std::sin(d); w.by = k * std::cos(d);
  w.cx = picW / 2.0f + right - w.ax * (scrW / 2.0f) - w.bx * (scrH / 2.0f);
  w.cy = picH / 2.0f - ahead - w.ay * (scrW / 2.0f) - w.by * (scrH / 2.0f);
  return w;
}

WarpGap warpGap(const MapScene& now, const MapScene& drawn) {
  float e, n;
  groundOffset(drawn.lat, drawn.lon, now.lat, now.lon, e, n);
  WarpGap g;
  g.px = std::sqrt(e * e + n * n) / static_cast<float>(now.mPerPx);
  g.deg = static_cast<float>(std::fabs(std::remainder(now.headingDeg - drawn.headingDeg, 360.0)));
  const float r = static_cast<float>(now.mPerPx / drawn.mPerPx);
  g.ratio = r >= 1 ? r : 1 / r;
  return g;
}

void warpBlit(const MapWarp& w, const uint16_t* pic, int picW, int picH, uint16_t* dst, int stride,
              int x0, int y0, int x1, int y1) {
  const int32_t dx = static_cast<int32_t>(std::lround(w.ax * 65536)), dy = static_cast<int32_t>(std::lround(w.ay * 65536));
  const uint32_t lw = static_cast<uint32_t>(picW), lh = static_cast<uint32_t>(picH);
  for (int v = y0; v <= y1; ++v, dst += stride) {
    // 16.16 fixed point; + 0.5 for the nearest pixel.
    int32_t x = static_cast<int32_t>(std::lround((w.ax * x0 + w.bx * v + w.cx + 0.5f) * 65536));
    int32_t y = static_cast<int32_t>(std::lround((w.ay * x0 + w.by * v + w.cy + 0.5f) * 65536));
    for (int i = 0, n = x1 - x0 + 1; i < n; ++i, x += dx, y += dy) {
      // Negative values wrap to huge unsigned ones, so one comparison covers both ends.
      const uint32_t px = static_cast<uint32_t>(x >> 16), py = static_cast<uint32_t>(y >> 16);
      dst[i] = px < lw && py < lh ? pic[py * lw + px] : 0;
    }
  }
}
