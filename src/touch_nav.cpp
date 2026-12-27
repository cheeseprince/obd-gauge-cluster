// touch_nav.cpp — see touch_nav.h.
#include "touch_nav.h"

#include <algorithm>

#include "readouts.h"
#include "touch_layout.h"

namespace {

// Lists move by a whole screen and stop at both ends.
void scroll(uint8_t& top, int rows, int dir) {
  const int last = std::max(0, rows - tl::kRows);
  top = (uint8_t)std::min(std::max(top + dir * tl::kRows, 0), last);
}

// The scrolling every list shares. True if the gesture was one of these.
bool listScroll(const TouchEvent& e, uint8_t& top, int rows) {
  const bool tap = e.g == Gesture::Tap;
  if (e.g == Gesture::SwipeUp || (tap && tl::kDown.has(e.x, e.y))) { scroll(top, rows, +1); return true; }
  if (e.g == Gesture::SwipeDown || (tap && tl::kUp.has(e.x, e.y))) { scroll(top, rows, -1); return true; }
  return false;
}

// Which entry of a list was tapped, -1 = none.
int listTap(const TouchEvent& e, int top, int rows) {
  if (e.g != Gesture::Tap) return -1;
  const int r = tl::rowAt(e.x, e.y);
  return r >= 0 && top + r < rows ? top + r : -1;
}

// − and +: once per tap, and again for as long as they are held.
int stepper(const TouchEvent& e) {
  if (e.g != Gesture::Tap && e.g != Gesture::Hold && e.g != Gesture::Repeat) return 0;
  return tl::kPlus.has(e.x, e.y) ? +1 : tl::kMinus.has(e.x, e.y) ? -1 : 0;
}

bool isPage(View v) { return v == View::Quad || v == View::Focus || v == View::Cameras; }

void openSettings(NavState& s) {
  menuReset(s.menu);
  nav::openMenu(s);
}

}  // namespace

uint32_t touchScreen(const NavState& s, bool alarmShown, Cover cover) {
  uint32_t k = (uint32_t)s.view;
  k = k << 5 | (s.view == View::Menu ? (uint32_t)s.menu.armed : 0);      // MenuItem::COUNT = no question
  k = k << 1 | (uint32_t)(s.view == View::TankPick && s.tank.editing);
  k = k << 1 | (uint32_t)alarmShown;
  k = k << 2 | (uint32_t)cover;
  return k << 5 | (uint32_t)menuVisibleCount();
}
static_assert((int)MenuItem::COUNT < 32, "touchScreen() keeps 5 bits for a menu item");

TouchResult touchApply(NavState& s, const TouchEvent& e, bool alarmShown, int vehicleRows, Cover cover, bool pagesLocked) {
  TouchResult r;
  if (e.g == Gesture::None) return r;
  const bool tap = e.g == Gesture::Tap;
  if (alarmShown) { r.ackAlarm = tap; return r; }
  if (cover == Cover::Card) { r.closeCard = tap; return r; }
  if (cover == Cover::Status && (s.view == View::Quad || s.view == View::Focus) && e.g != Gesture::Hold) return r;
  if (pagesLocked && isPage(s.view)) return r;
  const bool left = tap && tl::kLeftBtn.has(e.x, e.y), right = tap && tl::kRightBtn.has(e.x, e.y);
  const bool close = tap && tl::kClose.has(e.x, e.y);

  switch (s.view) {
    case View::Quad:
    case View::Cameras:
      if (e.g == Gesture::SwipeLeft) nav::pageStep(s, +1);
      else if (e.g == Gesture::SwipeRight) nav::pageStep(s, -1);
      else if (e.g == Gesture::Hold) openSettings(s);
      else if (tap && s.view == View::Quad) {
        const int c = tl::cellAt(e.x, e.y);
        if (c >= 0 && readoutAt(s.quadPage, c) >= 0) nav::tapCell(s, c);
      }
      break;

    case View::Focus:
      if (e.g == Gesture::SwipeLeft) nav::swipeLeft(s);
      else if (e.g == Gesture::SwipeRight) nav::swipeRight(s);
      else if (e.g == Gesture::Hold) openSettings(s);
      else if (tap) nav::tapBack(s);
      break;

    case View::Menu: {
      if (s.menu.armed != MenuItem::COUNT) {            // Reset trip? / Forget adapter?
        if (left || right) { s.menu.confirmYes = right; r.action = menuActivate(s.menu); }
        break;
      }
      const int n = menuVisibleCount();
      if (close) { nav::closeMenu(s); break; }
      if (listScroll(e, s.menuTop, n)) {                // the knob's row comes along
        int cur = 0;
        while (cur < n - 1 && menuVisibleAt(cur) != (MenuItem)s.menu.sel) cur++;
        cur = std::min(std::max(cur, (int)s.menuTop), std::min(s.menuTop + tl::kRows, n) - 1);
        s.menu.sel = (uint8_t)menuVisibleAt(cur);
        break;
      }
      const int i = listTap(e, s.menuTop, n);
      if (i >= 0) { s.menu.sel = (uint8_t)menuVisibleAt(i); r.action = menuActivate(s.menu); }
      break;
    }

    case View::TimeSet:
      if (const int d = stepper(e)) adjustField(s.editDt, s.editField, d);
      else if (right) { r.saveClock = true; s.view = View::Menu; }
      else if (left) s.view = View::Menu;
      else if (tap) for (uint8_t i = 0; i < 5; i++) if (tl::kClockField[i].has(e.x, e.y)) s.editField = i;
      break;

    case View::TankPick: {
      if (s.tank.editing) {                             // Custom size
        if (const int d = stepper(e)) tankPickMove(s.tank, d);
        else if (left) s.tank.editing = false;
        else if (right && tankPickActivate(s.tank, r.tankGal)) { r.setTank = true; s.view = View::Menu; }
        break;
      }
      const int n = tankRowCount();
      if (close) { s.view = View::Menu; break; }
      if (listScroll(e, s.listTop, n)) break;
      const int i = listTap(e, s.listTop, n);
      if (i < 0) break;
      s.tank.sel = (uint8_t)i;
      if (tankPickActivate(s.tank, r.tankGal)) { r.setTank = true; s.view = View::Menu; }
      break;
    }

    case View::VehiclePick: {                           // choosing restarts the gauge: mark, then Select
      if (close) { s.view = View::Menu; break; }
      if (tap && tl::kSelect.has(e.x, e.y)) { r.pickVehicle = true; s.view = View::Menu; break; }
      if (listScroll(e, s.listTop, vehicleRows)) break;
      const int i = listTap(e, s.listTop, vehicleRows);
      if (i >= 0) s.vehSel = (uint8_t)i;
      break;
    }

    case View::GpsStatus:
      if (tap) s.view = View::Menu;
      break;

    case View::AskUpdate:
      if (right) r.action = MenuAction::UpdateCameras;
      if (left || right) s.view = View::Quad;
      break;
  }
  return r;
}

KnobUse knobUse(View v, bool alarmShown, Cover cover, bool pressed) {
  // On the pages an alarm is handled by the caller, as before: turning still works.
  if (alarmShown && !isPage(v)) return pressed ? KnobUse::AckAlarm : KnobUse::Nothing;
  if (cover == Cover::Card) return pressed ? KnobUse::CloseCard : KnobUse::Nothing;
  return KnobUse::Normal;
}

int listFollow(int top, int cursor) {
  if (cursor < top) return cursor;
  if (cursor >= top + tl::kRows) return cursor - tl::kRows + 1;
  return top;
}
