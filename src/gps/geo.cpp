// geo.cpp — see geo.h.
#include "geo.h"

#include <cmath>

namespace geo {
namespace {
constexpr double kEarthRadiusM = 6371008.8;  // mean Earth radius (IUGG)
constexpr double kPi = 3.14159265358979323846;
inline double rad(double d) { return d * kPi / 180.0; }
inline double deg(double r) { return r * 180.0 / kPi; }
}  // namespace

double distanceM(double lat1, double lon1, double lat2, double lon2) {
  // Haversine: stable for the short distances this device cares about.
  const double dLat = rad(lat2 - lat1);
  const double dLon = rad(lon2 - lon1);
  const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                   std::cos(rad(lat1)) * std::cos(rad(lat2)) *
                   std::sin(dLon / 2) * std::sin(dLon / 2);
  return 2.0 * kEarthRadiusM * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
}

double bearingDeg(double lat1, double lon1, double lat2, double lon2) {
  const double p1 = rad(lat1), p2 = rad(lat2), dLon = rad(lon2 - lon1);
  const double y = std::sin(dLon) * std::cos(p2);
  const double x = std::cos(p1) * std::sin(p2) - std::sin(p1) * std::cos(p2) * std::cos(dLon);
  // atan2(0, 0) is 0, so identical points come back as "north" rather than NaN.
  return wrap360(deg(std::atan2(y, x)));
}

double wrap360(double d) {
  double r = std::fmod(d, 360.0);
  if (r < 0) r += 360.0;
  if (r >= 360.0) r -= 360.0;  // guards fmod rounding up to exactly 360
  return r;
}

double angleDiff(double a, double b) {
  const double d = std::fabs(wrap360(a) - wrap360(b));
  return d > 180.0 ? 360.0 - d : d;
}

}  // namespace geo
