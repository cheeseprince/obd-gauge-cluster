// gps_view.h — everything the GPS status page draws, gathered once per receiver
// update by gps_app.cpp (core 1). Plain data, so the host snapshot tool can
// render the page too.
#pragma once
#include <stdint.h>

#include "nmea.h"

struct GpsView {
  GpsFix fix;
  GpsStatus st;
  bool silent = true;     // nothing received for 3 s: unplugged, or no GPS fitted
  char pos[32] = "";      // "40.7100, -74.0100"
  char when[32] = "";     // "Thu 12/17 07:27 EST"
  int32_t firstFixS = -1; // seconds from power-on to the first fix (-1 = none yet)
  int32_t lastFixS = -1;  // seconds since the last valid position (-1 = never)
  float rate = 0;         // messages per second
  uint32_t seq = 0;       // bumped whenever anything above changed: redraw
};
