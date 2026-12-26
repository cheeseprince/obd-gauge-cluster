// format.h — distance label text for the arrow tips.
// Pure C++; host-tested in test/gps/test_format.cpp.
#pragma once
#include <stddef.h>

// >= 0.1 mi: miles to 2 decimals ("0.24 mi"); below: feet to the nearest 10 ("150 ft").
// metric: metres to the nearest 10 below 1 km ("400 m"), then "1.61 km".
void formatDistance(double distM, char* buf, size_t len, bool metric = false);
