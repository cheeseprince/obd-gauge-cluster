// gps_input.h — Air530Z receiver on UART1 (J15: RX = GPIO18, TX = GPIO17).
//
// poll() runs in the core-0 input task, NEXT TO buttonInput::update() and not
// inside it: update() returns early when no knob is fitted, and the GPS must
// keep working then. It handles a bounded number of bytes per pass so the knob
// is never delayed. Core 1 reads the result through get().
#pragma once
#include "nmea.h"

struct GpsSnap {
  GpsFix fix;               // already invalid if the last position is over 3 s old
  GpsStatus st;
  bool seen = false;        // any valid sentence since boot
  bool silent = true;       // no valid sentence for 3 s
  uint32_t firstFixMs = 0;  // millis() of the first position since boot (0 = none)
  uint32_t lastFixMs = 0;   // millis() of the latest position
};

namespace gpsInput {
void begin();            // setup(), before the tasks start
void poll();             // core-0 input task only
void get(GpsSnap& out);  // any core
}  // namespace gpsInput
