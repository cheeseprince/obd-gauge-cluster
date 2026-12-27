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

// Apply one gesture. `vehicleRows` = profiles + the Auto-detect row. `pagesLocked`: a knob
// is fitted and touch is set to settings only, so brushing the gauges must do nothing.
TouchResult touchApply(NavState& s, const TouchEvent& e, bool alarmShown, int vehicleRows,
                       Cover cover = Cover::None, bool pagesLocked = false);

// A number for "what can be pressed right now", for TouchGuard: it changes with the view,
// a question or editor on it, an alarm, a card, and the number of settings rows (a GPS
// that is found adds three, which moves the ones below).
uint32_t touchScreen(const NavState& s, bool alarmShown, Cover cover);

// The same for the knob: what a turn or a press may do, given what is on the screen.
enum class KnobUse : uint8_t {
  Normal,
  AckAlarm,    // the alarm lies over a settings screen: a press dismisses it
  CloseCard,   // a press closes the card (Version)
  Nothing      // what it would change can not be seen
};
KnobUse knobUse(View v, bool alarmShown, Cover cover, bool pressed);

// Keep the knob's row on the screen, moving a list no further than needed.
int listFollow(int top, int cursor);
