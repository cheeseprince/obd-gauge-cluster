#pragma once
#include "nav_model.h"
#include "touch_logic.h"

// touch_nav.h — what each gesture does on each screen, for a gauge with no knob.
// Pure C++; host-tested in test/test_touch_nav.cpp. It uses the same menu and
// navigation functions as the knob, so a new setting works with both.

// What the caller still has to do, exactly as it does after a knob press.
// What lies over the screen NavState says we are on. Only what can be seen may be pressed.
enum class Cover : uint8_t {
  None,
  Status,   // "Connecting to OBD..." over the gauge pages
  Card      // a card over everything (Version), or a WiFi flow that owns the screen
};

struct TouchResult {
  MenuAction action = MenuAction::None;
  bool  ackAlarm = false;     // dismiss the alarm on the screen
  bool  closeCard = false;    // Cover::Card was tapped
  bool  saveClock = false;    // write s.editDt to the clock
  bool  pickVehicle = false;  // commit s.vehSel (restarts the gauge)
  bool  setTank = false;      // store tankGal (0 = not set)
  float tankGal = 0;
};

// Apply one gesture. `vehicleRows` = profiles + the Auto-detect row.
TouchResult touchApply(NavState& s, const TouchEvent& e, bool alarmShown, int vehicleRows,
                       Cover cover = Cover::None);

// Must the finger that is down be ignored? Yes once the screen under it is no longer
// the one it was aimed at: the view changed, or an alarm or a card came up or went away.
bool touchStale(View atDown, View now, bool alarmAtDown, bool alarmNow,
                Cover coverAtDown = Cover::None, Cover coverNow = Cover::None);
