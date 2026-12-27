// gps_app.h — what the gauge does with an optional GPS (core 1): sets the clock,
// the time zone and the sunrise/sunset location, finds nearby cameras, and feeds
// the Cameras and GPS status pages.
// With no GPS fitted, none of this does anything.
//
// Privacy: one location is stored (gps_policy.h), positions are never logged to
// the SD card or the serial console, and nothing is sent anywhere.
#pragma once
#include <esp_partition.h>

#include "../nav_model.h"
#include "../settings.h"

namespace gpsApp {
void begin(Settings& s);                                    // after ui::begin()
void tick(uint32_t now, Settings& s, const NavState& nav, bool night);  // every loop(); cheap when nothing is new
uint32_t cameraCount();                                     // 0 = no camera list on this gauge
uint32_t cameraVersion();                                   // Unix time it was downloaded (0 = none)
void cameraDate(char* buf, size_t len);                     // "2026-12-17", or "none"
const esp_partition_t* spareSlot();                         // where an update goes: never the slot in use
bool askUpdateNow();                                        // list over 30 days old, parked, WiFi saved, not asked today
bool driving();                                             // GPS says we are moving
}  // namespace gpsApp
