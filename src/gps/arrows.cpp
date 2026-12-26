// arrows.cpp — see arrows.h.
#include "arrows.h"

#include <cmath>

#include "geo.h"

namespace {

int widthFor(double distM) {
  if (distM <= kArrowFullWidthM) return kArrowMaxW;
  if (distM >= kArrowThinM) return kArrowMinW;
  const double t = (kArrowThinM - distM) / (kArrowThinM - kArrowFullWidthM);  // 0 far .. 1 near
  return static_cast<int>(std::lround(kArrowMinW + t * (kArrowMaxW - kArrowMinW)));
}

}  // namespace

size_t buildArrows(const CameraHit* hits, size_t n, double headingDeg, Arrow* out, size_t maxOut) {
  size_t count = 0;
  for (size_t i = 0; i < n; ++i) {
    const double deg = geo::wrap360(hits[i].bearingDeg - headingDeg);
    // Greedy: hits arrive nearest-first, so the first arrow in a direction is the nearest.
    bool merged = false;
    for (size_t k = 0; k < count; ++k) {
      if (geo::angleDiff(out[k].screenDeg, deg) <= kClusterDeg) {
        ++out[k].count;
        merged = true;
        break;
      }
    }
    if (merged || count == maxOut) continue;
    out[count++] = Arrow{deg, hits[i].distM, 1, hits[i].brand, widthFor(hits[i].distM)};
  }
  return count;
}

size_t arrowsForFix(const GpsFix& fix, const CameraDb& db, const HeadingTracker& heading,
                    double radiusM, Arrow* out, size_t maxOut) {
  if (!fix.valid) return 0;
  static constexpr size_t kMaxHits = 64;
  CameraHit hits[kMaxHits];
  const size_t n = db.query(fix.lat, fix.lon, radiusM, hits, kMaxHits);
  return buildArrows(hits, n, heading.headingDeg(), out, maxOut);
}
