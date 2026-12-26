// gps_app.h — what the gauge does with an optional GPS (core 1): sets the clock,
// the time zone and the sunrise/sunset location, and feeds the GPS status page.
// With no GPS fitted, none of this does anything.
//
// Privacy: one location is stored (gps_policy.h), positions are never logged to
// the SD card or the serial console, and nothing is sent anywhere.
#pragma once
#include "../nav_model.h"
#include "../settings.h"

namespace gpsApp {
void begin(Settings& s);                                    // after ui::begin()
void tick(uint32_t now, Settings& s, const NavState& nav);  // every loop(); cheap when nothing is new
}  // namespace gpsApp
