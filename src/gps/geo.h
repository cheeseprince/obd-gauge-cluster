// geo.h — distance and bearing between two lat/lon points, plus angle helpers.
// Pure C++ (no Arduino), unit-tested on the host in test/test_geo.cpp.
#pragma once

namespace geo {

// Statute mile in metres.
constexpr double kMetersPerMile = 1609.344;

// Great-circle (haversine) distance in metres on a 6371008.8 m sphere.
double distanceM(double lat1, double lon1, double lat2, double lon2);

// Initial great-circle bearing from point 1 to point 2, degrees clockwise
// from true north, in [0, 360).
double bearingDeg(double lat1, double lon1, double lat2, double lon2);

// Normalise any angle in degrees to [0, 360).
double wrap360(double deg);

// Smallest absolute difference between two angles, in [0, 180].
double angleDiff(double a, double b);

}  // namespace geo
