// touch_logic.cpp — see touch_logic.h.
#include "touch_logic.h"

#include <cstdlib>

TouchEvent TouchLogic::update(const TouchSample& s, uint32_t now) {
  if (!s.down) {
    const bool lifted = down_ && !ignore_;
    down_ = ignore_ = false;
    if (!lifted || held_) return {};
    const int dx = x_ - x0_, dy = y_ - y0_, ax = abs(dx), ay = abs(dy);
    if (!moved_) return {Gesture::Tap, x0_, y0_};
    // Clearly one direction: the longer side at least 1.5 times the other.
    if (ax >= SWIPE_PX && 2 * ax >= 3 * ay) return {dx < 0 ? Gesture::SwipeLeft : Gesture::SwipeRight, x0_, y0_};
    if (ay >= SWIPE_PX && 2 * ay >= 3 * ax) return {dy < 0 ? Gesture::SwipeUp : Gesture::SwipeDown, x0_, y0_};
    return {};
  }
  if (ignore_) { down_ = true; return {}; }
  if (!down_) {                              // finger just went down
    down_ = true;
    moved_ = held_ = false;
    x0_ = x_ = s.x;
    y0_ = y_ = s.y;
    t0_ = now;
    return {};
  }
  x_ = s.x;
  y_ = s.y;
  if (abs(x_ - x0_) >= TAP_PX || abs(y_ - y0_) >= TAP_PX) moved_ = true;
  if (held_) {
    if (moved_ || now - t0_ < REPEAT_MS) return {};
    t0_ = now;
    return {Gesture::Repeat, x0_, y0_};
  }
  if (!moved_ && now - t0_ >= HOLD_MS) {     // unsigned difference: safe across the clock wrap
    held_ = true;
    t0_ = now;
    return {Gesture::Hold, x0_, y0_};
  }
  return {};
}

bool TouchFinger::report(int fingers, uint8_t id, int16_t x, int16_t y, uint32_t now, TouchSample& out) {
  lastMs_ = now;
  if (fingers == 0) {
    down_ = dropped_ = false;
    out = {false, x_, y_};
    return true;
  }
  if (dropped_) return false;
  if (fingers > 1 || (down_ && id != id_)) { dropped_ = true; return false; }
  down_ = true;
  id_ = id;
  x_ = x;
  y_ = y;
  out = {true, x_, y_};
  return true;
}

bool TouchFinger::quiet(uint32_t now, TouchSample& out) {
  if (down_ && now - lastMs_ > SILENT_MS) dropped_ = true;
  if (dropped_) return false;
  out = {down_, x_, y_};
  return true;
}

bool TouchGuard::drop(bool down, uint32_t screen, uint32_t now) {
  if (first_) { first_ = false; screen_ = screen; changedMs_ = now - SETTLE_MS; }
  const bool changed = screen != screen_;
  if (changed) { screen_ = screen; changedMs_ = now; }
  if (down && !down_) bad_ = now - changedMs_ < SETTLE_MS;       // just landed
  else if (down_ && changed) bad_ = true;                         // changed under it
  const bool drop = bad_ && (down || down_);
  if (!down) bad_ = false;
  down_ = down;
  return drop;
}
