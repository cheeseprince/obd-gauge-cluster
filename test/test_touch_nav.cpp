// Host tests for src/touch_nav.* — what each gesture does on every screen.
#include <cstdio>
#include <initializer_list>
#include "obd_source.h"
#include "readouts.h"
#include "touch_layout.h"
#include "touch_nav.h"
#include "vehicle_active.h"
extern const VehicleProfile GM_SIERRA_LZ0_PROFILE;

static int failures = 0;
static void check(bool c, const char* m) { if (!c) { printf("FAIL: %s\n", m); failures++; } }

constexpr int kVehicles = 9;
static TouchResult go(NavState& s, Gesture g, int x = 240, int y = 160, bool alarm = false) {
  return touchApply(s, {g, (int16_t)x, (int16_t)y}, alarm, kVehicles);
}
static TouchResult tap(NavState& s, const TRect& r, bool alarm = false) {
  return go(s, Gesture::Tap, r.x + r.w / 2, r.y + r.h / 2, alarm);
}
static bool nothing(const TouchResult& r) {
  return r.action == MenuAction::None && !r.ackAlarm && !r.saveClock && !r.pickVehicle && !r.setTank;
}
// Tap the settings row showing `it`, scrolling to it as a person would.
static TouchResult tapItem(NavState& s, MenuItem it) {
  for (int guard = 0; guard < 10; guard++) {
    for (int i = 0; i < tl::kRows; i++)
      if (menuVisibleAt(s.menuTop + i) == it) return tap(s, tl::row(i));
    tap(s, tl::kDown);
  }
  check(false, "row not reachable");
  return {};
}

int main() {
  g_activeProfile = &GM_SIERRA_LZ0_PROFILE;
  const int pages = readoutPageCount();
  const View all[] = {View::Quad, View::Focus, View::Menu, View::TimeSet, View::VehiclePick,
                      View::TankPick, View::GpsStatus, View::Cameras, View::AskUpdate};

  // --- An alarm takes every tap, on every screen, and nothing else happens.
  for (View v : all) {
    for (int y : {20, 100, 200, 285}) {
      NavState s; s.view = v;
      const TouchResult r = go(s, Gesture::Tap, 300, y, true);
      check(r.ackAlarm && r.action == MenuAction::None && !r.pickVehicle && !r.setTank && !r.saveClock && s.view == v,
            "alarm: a tap only dismisses it");
    }
    NavState s; s.view = v;
    check(nothing(go(s, Gesture::Hold, 240, 160, true)) && s.view == v, "alarm: a hold does nothing");
  }

  // --- Gauge pages.
  {
    nav::setCamerasPage(false);
    NavState s;
    go(s, Gesture::SwipeLeft);
    check(s.view == View::Quad && s.quadPage == 1, "swipe left: next page");
    go(s, Gesture::SwipeRight); go(s, Gesture::SwipeRight);
    check(s.view == View::Quad && s.quadPage == pages - 1, "swipe right wraps to the last page");
    go(s, Gesture::SwipeLeft);
    check(s.quadPage == 0, "and swipe left wraps back");
    nav::setCamerasPage(true);
    go(s, Gesture::SwipeRight);
    check(s.view == View::Cameras, "with a GPS, Cameras is before the first page");
    go(s, Gesture::SwipeRight);
    check(s.view == View::Quad && s.quadPage == pages - 1, "and after the last one");
    go(s, Gesture::SwipeLeft);
    check(s.view == View::Cameras, "last page, swipe left: Cameras");
    check(nothing(go(s, Gesture::Tap)) && s.view == View::Cameras, "a tap on Cameras does nothing");
    go(s, Gesture::Hold);
    check(s.view == View::Menu, "hold on Cameras: settings");
    tap(s, tl::kClose);
    check(s.view == View::Cameras, "closing them comes back to Cameras");
    go(s, Gesture::SwipeLeft);
    check(s.view == View::Quad && s.quadPage == 0, "Cameras, swipe left: first page");
    nav::setCamerasPage(false);
  }
  {  // tap a tile, and back
    NavState s;
    s.quadPage = 1;
    tap(s, tl::kCell[2]);
    check(s.view == View::Focus && s.focus == nav::statForCell(1, 2), "tap zooms that gauge");
    const StatId was = s.focus;
    go(s, Gesture::SwipeLeft);
    check(s.view == View::Focus && s.focus != was, "zoomed, swipe: next gauge");
    go(s, Gesture::SwipeRight);
    check(s.focus == was, "and back again");
    go(s, Gesture::Tap);
    check(s.view == View::Quad && s.quadPage == 1, "tap: back to its page");
    go(s, Gesture::Tap, 240, 10);
    check(s.view == View::Quad, "a tap on the header does nothing");
    for (int p = 0; p < pages; p++) for (int c = 0; c < 4; c++) if (readoutAt(p, c) < 0) {
      s.quadPage = p;
      tap(s, tl::kCell[c]);
      check(s.view == View::Quad, "a tap on an empty tile does nothing");
    }
    go(s, Gesture::Hold);
    check(s.view == View::Menu && s.menuTop == 0, "hold: settings, from the top");
  }

  // --- Settings.
  menuSetGps(false);
  {
    NavState s;
    go(s, Gesture::Hold);
    for (int i = 0; i < tl::kRows; i++) {
      NavState k = s;
      MenuState m; m.sel = (uint8_t)menuVisibleAt(i);
      const MenuAction want = menuActivate(m);
      check(tap(k, tl::row(i)).action == want, "a tap acts on the row under it");
    }
    tap(s, tl::kDown);
    check(s.menuTop == 6, "down: six rows");
    for (int i = 0; i < 5; i++) go(s, Gesture::SwipeUp);
    check(s.menuTop == menuVisibleCount() - tl::kRows, "stops at the end");
    go(s, Gesture::SwipeDown);
    check(s.menuTop == menuVisibleCount() - 2 * tl::kRows, "swipe down: back six rows");
    for (int i = 0; i < 5; i++) tap(s, tl::kUp);
    check(s.menuTop == 0, "stops at the top");
    // Rows that are not shown can not be pressed: every reachable row is a visible one.
    for (int t = 0; t <= menuVisibleCount() - tl::kRows; t++)
      for (int i = 0; i < tl::kRows; i++) check(menuItemVisible(menuVisibleAt(t + i)), "only rows that are shown");
    check(menuVisibleAt(menuVisibleCount()) == MenuItem::COUNT && menuVisibleAt(-1) == MenuItem::COUNT, "no row past the ends");
    check(nothing(go(s, Gesture::Hold)) && s.view == View::Menu, "hold in settings does nothing");
    tap(s, tl::kClose);
    check(s.view == View::Quad, "close");
  }
  for (MenuItem it : {MenuItem::ResetTrip, MenuItem::ForgetAdapter}) {
    const MenuAction act = it == MenuItem::ResetTrip ? MenuAction::ResetTrip : MenuAction::ForgetAdapter;
    NavState s;
    go(s, Gesture::Hold);
    check(nothing(tapItem(s, it)) && s.menu.armed == it, "asks first");
    check(nothing(go(s, Gesture::Tap, 240, 100)) && s.menu.armed == it, "a tap beside the buttons does nothing");
    check(nothing(tap(s, tl::kLeftBtn)) && s.menu.armed == MenuItem::COUNT, "No");
    tapItem(s, it);
    check(tap(s, tl::kRightBtn).action == act && s.menu.armed == MenuItem::COUNT, "Yes");
  }

  // --- Clock.
  {
    NavState s;
    s.view = View::TimeSet;
    s.editDt = DateTime{2026, 12, 26, 9, 30, 0};
    tap(s, tl::kClockField[3]);
    check(s.editField == 3, "tap a field to choose it");
    tap(s, tl::kPlus);
    check(s.editDt.h == 10, "+");
    go(s, Gesture::Hold, 300, 200); go(s, Gesture::Repeat, 300, 200);
    check(s.editDt.h == 12, "holding + keeps counting");
    tap(s, tl::kMinus);
    check(s.editDt.h == 11, "-");
    check(tap(s, tl::kRightBtn).saveClock && s.view == View::Menu && s.editDt.h == 11, "Save");
    s.view = View::TimeSet;
    check(nothing(tap(s, tl::kLeftBtn)) && s.view == View::Menu, "Cancel");
  }

  // --- Fuel tank.
  {
    NavState s;
    s.view = View::TankPick;
    TouchResult r = tap(s, tl::row(2));
    check(r.setTank && r.tankGal == TANK_PRESETS[2] && s.view == View::Menu, "tap a size");
    s.view = View::TankPick; s.listTop = 0; s.tank = TankPickState{};
    while (s.listTop + tl::kRows <= tankRowCustom()) go(s, Gesture::SwipeUp);
    check(nothing(tap(s, tl::row(tankRowCustom() - s.listTop))) && s.tank.editing, "Custom opens its editor");
    tap(s, tl::kPlus);
    check(nothing(tap(s, tl::kLeftBtn)) && !s.tank.editing && s.view == View::TankPick, "Cancel: back to the list");
    s.tank = TankPickState{};
    tap(s, tl::row(tankRowCustom() - s.listTop));
    tap(s, tl::kPlus);
    r = tap(s, tl::kRightBtn);
    check(r.setTank && r.tankGal == 30.5f && s.view == View::Menu, "Custom, +, Save");
    s.view = View::TankPick; s.tank = TankPickState{};
    r = tap(s, tl::row(tankRowUnset() - s.listTop));
    check(r.setTank && r.tankGal == 0, "Not set");
    s.view = View::TankPick;
    check(nothing(tap(s, tl::kClose)) && s.view == View::Menu, "close");
  }

  // --- Vehicle: one tap must never restart the gauge.
  {
    NavState s;
    s.view = View::VehiclePick;
    check(nothing(tap(s, tl::row(3))) && s.vehSel == 3 && s.view == View::VehiclePick, "a tap only marks it");
    go(s, Gesture::SwipeUp);
    check(s.listTop == kVehicles - tl::kRows && s.vehSel == 3, "scrolling keeps the mark");
    tap(s, tl::row(5));
    check(s.vehSel == kVehicles - 1, "the last one can be reached");
    check(tap(s, tl::kSelect).pickVehicle && s.view == View::Menu, "Select");
    s.view = View::VehiclePick;
    check(nothing(tap(s, tl::kClose)) && s.view == View::Menu, "close without choosing");
  }

  // --- The rest.
  {
    NavState s;
    s.view = View::GpsStatus;
    check(nothing(go(s, Gesture::SwipeLeft)) && s.view == View::GpsStatus, "GPS status: a swipe does nothing");
    go(s, Gesture::Tap);
    check(s.view == View::Menu, "GPS status: tap goes back");
    s.view = View::AskUpdate;
    check(nothing(go(s, Gesture::Tap, 240, 100)) && s.view == View::AskUpdate, "question: a tap beside the buttons does nothing");
    check(tap(s, tl::kRightBtn).action == MenuAction::UpdateCameras && s.view == View::Quad, "Update");
    s.view = View::AskUpdate;
    check(nothing(tap(s, tl::kLeftBtn)) && s.view == View::Quad, "Not now");
  }

  // --- Only what can be seen can be pressed. (Found by hand: a tap on the Version card
  // opened WiFi setup, the settings row hidden under it.)
  for (View v : all)
    for (int y : {20, 60, 100, 140, 180, 220, 260, 300}) {
      NavState s; s.view = v; s.menuTop = 6;
      const TouchResult r = touchApply(s, {Gesture::Tap, 300, (int16_t)y}, false, kVehicles, Cover::Card);
      check(r.closeCard && r.action == MenuAction::None && !r.pickVehicle && !r.setTank && !r.saveClock &&
            s.view == v && s.vehSel == 0 && s.menu.armed == MenuItem::COUNT, "a tap on a card only closes it");
      for (Gesture g : {Gesture::Hold, Gesture::SwipeLeft, Gesture::SwipeUp})
        check(nothing(touchApply(s, {g, 300, (int16_t)y}, false, kVehicles, Cover::Card)) && s.view == v, "nothing else does anything");
    }
  for (View v : {View::Quad, View::Focus}) {
    NavState s; s.view = v;
    for (Gesture g : {Gesture::Tap, Gesture::SwipeLeft, Gesture::SwipeRight}) {
      touchApply(s, {g, 100, 100}, false, kVehicles, Cover::Status);
      check(s.view == v && s.quadPage == 0, "connecting: the gauges underneath can not be pressed");
    }
    touchApply(s, {Gesture::Hold, 100, 100}, false, kVehicles, Cover::Status);
    check(s.view == View::Menu, "connecting: hold still opens settings");
    MenuState m; m.sel = (uint8_t)menuVisibleAt(0);
    check(touchApply(s, {Gesture::Tap, 100, 60}, false, kVehicles, Cover::Status).action == menuActivate(m), "and settings, drawn on top, work");
  }
  check(touchStale(View::Menu, View::Menu, false, false, Cover::None, Cover::Card), "a card came up under the finger");
  check(touchStale(View::Menu, View::Menu, false, false, Cover::Card, Cover::None), "a card went away under the finger");

  // --- A finger aimed at a screen that is gone.
  check(!touchStale(View::Menu, View::Menu, false, false), "same screen: fine");
  check(touchStale(View::AskUpdate, View::Quad, false, false), "the screen changed under the finger");
  check(touchStale(View::Menu, View::Menu, false, true), "an alarm came up under the finger");
  check(touchStale(View::Menu, View::Menu, true, false), "an alarm went away under the finger");
  check(!touchStale(View::Quad, View::Quad, true, true), "a tap aimed at the alarm");

  printf(failures ? "\n%d FAILED\n" : "\nALL PASS\n", failures);
  return failures ? 1 : 0;
}
