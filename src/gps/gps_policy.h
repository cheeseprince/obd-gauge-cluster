// gps_policy.h — when GPS data may change the clock or the stored location,
// and the rules for the camera range and camera list updates.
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

// Camera range options: 0.1 / 0.25 / 0.5 / 1 mi. A bad index means 0.25 mi.
constexpr int kCamRangeCount = 4;
constexpr uint8_t kCamRangeDefault = 1;
double camRangeM(uint8_t idx);
const char* camRangeLabel(uint8_t idx, bool metric);
uint8_t nextCamRange(uint8_t idx);  // cycles; a bad index restarts at 0

// --- Camera list updates. Times are Unix seconds; 0 = never. ---

// Ask the driver to update? The list is over 30 days old, no check since then
// found it still current, and today has not asked yet.
bool cameraAskDue(int64_t now, int64_t downloaded, int64_t checked, int64_t asked);
// Refuse a list that lost over a fifth of its cameras, or is too small to be the US.
bool cameraListPlausible(uint32_t fresh, uint32_t current);
// "Sat, 26 Dec 2026 21:05:09 GMT" -> Unix seconds, 0 if malformed.
int64_t parseHttpDate(const char* s);
// Seconds since 1970 of a wall-clock reading, zone ignored: good enough for ages in days.
int64_t wallSeconds(const DateTime& t);
