// format.cpp — see format.h.
#include "format.h"

#include <cmath>
#include <cstdio>

#include "geo.h"

void formatDistance(double distM, char* buf, size_t len, bool metric) {
  if (metric) {
    const long m = std::lround(distM / 10.0) * 10;
    if (m < 1000) std::snprintf(buf, len, "%ld m", m);
    else std::snprintf(buf, len, "%.2f km", distM / 1000.0);
    return;
  }
  const double miles = distM / geo::kMetersPerMile;
  if (miles >= 0.1 - 1e-9) {
    std::snprintf(buf, len, "%.2f mi", miles);
  } else {
    const long feet = std::lround(distM * 3.28084 / 10.0) * 10;  // nearest 10 ft
    std::snprintf(buf, len, "%ld ft", feet);
  }
}
