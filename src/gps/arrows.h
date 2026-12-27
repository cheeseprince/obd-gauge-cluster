// arrows.h — turn camera hits into on-screen arrows.
// Pure C++; host-tested in test/gps/test_arrows.cpp.
//
// screenDeg: 0 = straight up (front of truck, or north in NORTH UP), clockwise.
// Hits within 15 degrees of an existing arrow merge into it (count++), keeping
// the nearest hit's angle, distance and brand. Width depends on distance only
// (not the range setting): kArrowMinW from kArrowThinM (0.25 mi) out, growing to
// kArrowMaxW at 50 ft, so far arrows stay thin at the 1 mi setting.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "camera_db.h"
#include "heading.h"
#include "nmea.h"

constexpr int kArrowMinW = 6;             // px from kArrowThinM (0.25 mi) out
constexpr int kArrowMaxW = 40;            // px when very close
constexpr double kArrowFullWidthM = 15.24;  // 50 ft
constexpr double kArrowThinM = 0.25 * 1609.344;  // thin from 0.25 mi out
constexpr double kClusterDeg = 15.0;

struct Arrow {
  double screenDeg;  // [0, 360), 0 = up, clockwise
  double distM;      // nearest camera in this arrow
  int count;         // cameras merged into this arrow (x N label when > 1)
  uint8_t brand;     // nearest camera's brand index
  int widthPx;
};

// hits must be nearest-first (as CameraDb::query returns them).
size_t buildArrows(const CameraHit* hits, size_t n, double headingDeg, Arrow* out, size_t maxOut);

// Query + build for the current fix. Returns 0 when the fix is not valid, so a
// lost fix never draws arrows from a stale position.
size_t arrowsForFix(const GpsFix& fix, const CameraDb& db, const HeadingTracker& heading,
                    double radiusM, Arrow* out, size_t maxOut);
