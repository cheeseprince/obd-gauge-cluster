#pragma once
#include "app_types.h"
#include "nav_model.h"
#include "history.h"
#include "settings.h"        // Settings
#include "rtc.h"             // DateTime
#include "gps/gps_view.h"    // GpsView (Cameras and GPS status pages)

enum class Theme { Day, Night };

namespace ui {
void begin(const Settings& s);                           // build static objects once (splash needs the detected identity)
// Renders the active screen. In Focus view the 5-min trend graph is drawn from `hist`.
void render(const GaugeSet& gs, const NavState& nav, Theme theme, const HistorySet& hist, bool metric);
bool anyAlarm(const GaugeSet& gs);                       // true if any thresholded stat is Amber or Red
// Full-screen status overlay (OBD connecting / scanning / OTA). nullptr = hide,
// show gauges. Theme-aware: night renders amber.
void showStatus(const char* msg, Theme t = Theme::Day);
void showMenu(const MenuState& m, const Settings& s, Theme t, const DateTime& now);   // settings overlay (clock in header)
void hideMenu();
void showTimeSet(const DateTime& dt, uint8_t field, Theme t);   // date/time editor overlay
void hideTimeSet();
void showVehiclePick(uint8_t sel, bool autoOn, Theme t);   // vehicle-profile picker overlay (Pick Vehicle); row 0 = Auto-detect
void hideVehiclePick();
void showTankPick(const TankPickState& t, Theme th);   // fuel-tank capacity picker overlay (Fuel tank)
void hideTankPick();
// No knob: call once, after buttonInput::begin(). Settings screens become touch
// screens, and the box that marks the knob's position is not drawn.
void setTouchMode();
// Draws whichever settings screen `n` is on, or none. Replaces the show/hide calls above.
void showTouch(const NavState& n, const Settings& s, Theme th, const char* cameraDate);
// Boot identity splash. rtcValid gates the clock line: valid -> date/time,
// invalid on an RTC board -> "--:--" (hints at a dead coin cell), invalid on a
// no-RTC board (knob) -> no clock line at all.
void showSplash(const DateTime& now, bool rtcValid);
void hideSplash();
// Press-to-dismiss + startup grace for the full-screen alarm overlay.
void suppressAlarms(bool suppress);   // true during startup grace: hide the overlay
// Data for the Cameras and GPS status pages; the pointer must stay valid.
void setGps(const GpsView* v);
// Hide the status overlay WITHOUT marking the OBD link up (showStatus(nullptr)
// turns the Bluetooth icon blue). For the GPS pages while OBD is disconnected.
void hideStatusUnlinked();
void ackAlarm();                       // dismiss the currently-shown alarm overlay
bool alarmShown();                     // true if the overlay is currently up
bool statusShown();                    // true if the status card covers the gauges
}  // namespace ui
