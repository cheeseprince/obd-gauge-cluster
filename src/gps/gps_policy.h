// gps_policy.h — when GPS data may change the clock or the stored location.
// Pure C++; host-tested in test/gps/test_gps_policy.cpp.
#pragma once
#include <stdint.h>

#include "../rtc.h"    // DateTime
#include "../solar.h"  // GeoLocation

// UTC -> local wall clock for `g`, exact at both DST changes (unlike
// utcToLocal(), which reads the repeated November hour one hour fast).
DateTime gpsLocal(int64_t utc, const GeoLocation& g);

// Set the RTC only if it is invalid or off by 2 s or more, to avoid pointless
// I2C writes while it is already right.
bool clockNeedsSet(bool rtcValid, const DateTime& rtc, const DateTime& want);

// Store a new location only when none is set, it moved about 25 miles, or the
// time zone changed. This is the ONLY position ever written to the device: one
// place, replaced, never a history. Sunset moves ~2 minutes in that distance.
bool locationNeedsSave(const GeoLocation& stored, const GeoLocation& now);
