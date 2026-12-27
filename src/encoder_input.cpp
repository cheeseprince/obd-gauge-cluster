// Nav-input HAL for the CrowPanel Advance — Modulino I2C rotary encoder.
// Implements the buttonInput:: interface declared in button_input.h. The
// namespace name is historical — it was a PCF8574 button expander on the retired
// Elecrow board; on this board it is the rotary encoder. This is the only
// implementation that ships.
//
// begin() discovers the knob over I2C and reports it; update() reads it and
// drives the nav cursor. See update() for the three things that are not
// obvious: the ~66 Hz I2C throttle, the 30 ms button debounce (the raw line
// bounces — bring-up log), and the deferred rtcWrite, which is kept OUTSIDE
// the nav spinlock because it is another I2C transaction.
#include <Arduino.h>
#include <Wire.h>
#include <Modulino.h>
#include "button_input.h"     // the buttonInput:: interface this file implements
#include "board_caps.h"       // HAS_RTC / HAS_SD_SLOT for menu-row visibility
#include "encoder_logic.h"
#include "nav_model.h"
#include "settings_menu.h"
#include "touch_input.h"       // the touch panel, when there is no knob
#include "touch_layout.h"      // tl::kRows
#include "touch_nav.h"
#include "rtc.h"               // rtcRead / rtcWrite / adjustField / DateTime
#include "ui.h"               // ui::alarmShown / ui::ackAlarm (press-to-dismiss)
#include "vehicle_registry.h"  // profileCount (Pick Vehicle cursor range)

// ModulinoKnob::get() returns 0 when the I2C read fails, which looks like a real
// position: the cursor would jump by the whole count and back. This reports the
// failure instead, and gets position and button from ONE transfer.
class Knob : public ModulinoKnob {
 public:
  bool sample(int16_t& pos, bool& pressed) {
    uint8_t b[3];
    if (!read(b, 3)) return false;
    pos = (int16_t)(b[0] | (b[1] << 8));
    pressed = b[2] != 0;
    return true;
  }
};
static Knob knob;
static EncoderLogic logic;
static bool g_present = false;
static bool g_touch = false;     // the touch panel answered
static volatile bool g_touchPages = false;   // see setTouchPages()
static TouchLogic touchLogic;
static TouchGuard touchGuard;
static volatile bool g_card = true;      // see setCard(); the start-up picture comes first
static volatile bool g_cardTap = false;
static volatile MenuAction g_menuAction = MenuAction::None;  // set on core 0, consumed by loop() (core 1)
// Vehicle-pick commit queue: this file has no access to main.cpp's `settings`
// global (same reason g_menuAction exists) — core 0 only queues *which* index
// was picked; loop() (core 1, where `settings`/saveSettings live) performs the
// actual settings.vehicleKey write + saveSettings + ESP.restart(). Mirrors the
// g_menuAction/consumeMenuAction pattern exactly (see e.g. ToggleNight/ForgetAdapter).
static volatile bool    g_vehCommitReq = false;
static volatile uint8_t g_vehCommitSel = 0;
// Vehicle-pick cursor seed: pushed from main.cpp (core 1, where `settings`
// lives) every loop so the picker always opens on the CURRENT state — row 0
// (Auto-detect) when settings.vehicleAuto, else the locked profile's row —
// instead of always resetting to Auto-detect. See setVehiclePickSeed().
static volatile uint8_t g_vehPickSeed = 0;
// Fuel-tank commit queue + cursor seed — same core-0/core-1 split as the
// vehicle picker above: core 0 queues the chosen capacity, loop() writes it to
// `settings` and persists. The seed is the CURRENT effective capacity, so the
// picker opens on the row that is already correct (one click to confirm).
static volatile bool  g_tankCommitReq = false;
static volatile float g_tankCommitGal = 0.0f;
static volatile float g_tankPickSeed  = 0.0f;
static portMUX_TYPE navMux = portMUX_INITIALIZER_UNLOCKED;
// RTC write queue (one deep; the newest request wins). Guarded by navMux.
enum class RtcReq : uint8_t { Idle, Pending, Ok, Failed };
static RtcReq   g_rtcReq = RtcReq::Idle;
static DateTime g_rtcWant{};

// A settings row was used, by knob or by touch: open its screen here, or queue it for
// loop(). Call with navMux held.
static void onMenuAction(NavState& s, MenuAction a) {
  if (a == MenuAction::CloseMenu)        nav::closeMenu(s);
  else if (a == MenuAction::OpenTimeSet) { s.editDt = s.rtcNow; s.editField = 0; s.view = View::TimeSet; }
  else if (a == MenuAction::OpenVehiclePick) { s.vehSel = g_vehPickSeed; s.listTop = (uint8_t)menuWindowTop(s.vehSel, profileCount() + 1, tl::kRows); s.view = View::VehiclePick; }  // seed to Auto-detect row or the current lock (pushed by main.cpp; no `settings` access here — see g_vehCommit*/g_vehPickSeed above)
  else if (a == MenuAction::OpenTankPick) { tankPickSeed(s.tank, g_tankPickSeed); s.listTop = (uint8_t)menuWindowTop(s.tank.sel, tankRowCount(), tl::kRows); s.view = View::TankPick; }
  else if (a == MenuAction::OpenGpsStatus) s.view = View::GpsStatus;
  else if (a == MenuAction::OpenCameras)   s.view = View::Cameras;
  // ForgetAdapter/ResetTrip must ALSO close the menu, same as CloseMenu:
  // their feedback lives OUTSIDE the menu overlay (the status overlay for
  // Forget; the gauges for Reset trip), and the status and settings screens are both
  // full-screen LV_OPA_COVER children of lv_layer_top() with the menu built
  // after (and therefore drawn on top of) the status overlay — see ui.cpp
  // begin(). Leaving the menu open paints the ack
  // underneath it, invisibly.
  else if (a == MenuAction::ForgetAdapter || a == MenuAction::ResetTrip) {
    g_menuAction = a;        // applied by loop()
    s.view = View::Quad;     // close the menu so the feedback is visible
  }
  else if (a != MenuAction::None)        g_menuAction = a;   // applied by loop()
}

static Cover coverNow() { return g_card ? Cover::Card : ui::statusShown() ? Cover::Status : Cover::None; }

// One reading of the touch panel. Runs on the core-0 I/O task.
static void updateTouch(NavState& s, uint32_t now) {
  TouchSample p{false, 0, 0};
  if (!touchInput::read(p)) {                 // I2C: outside the lock
    touchLogic.cancel();                      // stays cancelled until a reading shows the finger lifted
    return;
  }
  bool save = false;
  DateTime toSave{};

  portENTER_CRITICAL(&navMux);
  const bool alarm = ui::alarmShown();
  const Cover cover = coverNow();
  TouchEvent e = touchLogic.update(p, now);
  if (touchGuard.drop(p.down, touchScreen(s, alarm, cover), now)) { touchLogic.cancel(); e = TouchEvent{}; }
  const TouchResult r = touchApply(s, e, alarm, profileCount() + 1, cover, g_present && !g_touchPages);
  if (r.closeCard) g_cardTap = true;
  if (r.ackAlarm) ui::ackAlarm();
  if (r.action != MenuAction::None) onMenuAction(s, r.action);
  if (r.saveClock) { toSave = s.editDt; save = true; }
  if (r.pickVehicle) { g_vehCommitSel = s.vehSel; g_vehCommitReq = true; }
  if (r.setTank) { g_tankCommitGal = r.tankGal; g_tankCommitReq = true; }
  portEXIT_CRITICAL(&navMux);

  if (save) rtcWrite(toSave);
}

namespace buttonInput {

void begin() {
  Wire.setPins(15, 16);          // I2C-OUT port; Modulino calls Wire.begin() internally
  Modulino.begin(Wire);
  g_present = knob.begin();      // auto-discovers the knob (0x3A / 0x74)
  menuSetCaps(HAS_RTC, HAS_SD_SLOT, HAS_OTA);   // dash: all true — full menu
  Serial.printf("[encoder] %s\n", g_present ? "found" : "MISSING");
  g_touch = touchInput::begin();
  Serial.printf("[touch] %s\n", g_touch ? "found" : "MISSING");
  menuSetTouch(g_present && g_touch);
}

// Read the encoder and drive nav: each detent moves the cursor (CW = next),
// a short press enters Focus / backs out. Runs on the core-0 I/O task.
void update(NavState& s) {
  if (!g_present && !g_touch) return;
  const uint32_t now = millis();
  static uint32_t lastRead = 0;
  if (now - lastRead < 15) return;          // throttle I2C reads to ~66 Hz
  lastRead = now;
  if (g_touch) updateTouch(s, now);
  if (!g_present) return;

  int16_t pos;
  bool rawPressed;
  if (!knob.sample(pos, rawPressed)) return;   // failed read: skip this pass, the next one catches up

  // Debounce the button (the raw line bounces — see bring-up log).
  static bool dbState = false, lastRaw = false;
  static uint32_t lastChange = 0;
  if (rawPressed != lastRaw) { lastRaw = rawPressed; lastChange = now; }
  if (now - lastChange >= 30) dbState = rawPressed;

  const int32_t d = logic.rotation(pos);    // signed detents since last read
  const EncEvent ev = logic.button(dbState, now);

  bool saveReq = false; DateTime toSave{};   // rtcWrite deferred until after unlock (I2C)

  portENTER_CRITICAL(&navMux);
  const KnobUse use = knobUse(s.view, ui::alarmShown(), coverNow(), ev == EncEvent::PressShort);
  if (use == KnobUse::AckAlarm) ui::ackAlarm();
  else if (use == KnobUse::CloseCard) g_cardTap = true;
  else if (use == KnobUse::Nothing) {}
  else if (s.view == View::Menu) {
    for (int32_t i = 0; i < d; i++) menuMove(s.menu, +1);   // CW = down
    for (int32_t i = 0; i > d; i--) menuMove(s.menu, -1);   // CCW = up
    if (d) {
      int cur = 0;
      while (cur < menuVisibleCount() - 1 && menuVisibleAt(cur) != (MenuItem)s.menu.sel) cur++;
      s.menuTop = (uint8_t)listFollow(s.menuTop, cur);
    }
    if (ev == EncEvent::PressShort) {
      onMenuAction(s, menuActivate(s.menu));
    }
    if (ev == EncEvent::PressLong) nav::closeMenu(s);          // hold closes
  } else if (s.view == View::TimeSet) {
    for (int32_t i = 0; i < d; i++) adjustField(s.editDt, s.editField, +1);
    for (int32_t i = 0; i > d; i--) adjustField(s.editDt, s.editField, -1);
    if (ev == EncEvent::PressShort) s.editField = (uint8_t)((s.editField + 1) % 5);  // next field, Min->Y
    if (ev == EncEvent::PressLong)  { toSave = s.editDt; saveReq = true; s.view = View::Menu; }  // save + back
  } else if (s.view == View::VehiclePick) {
    int n = profileCount() + 1;                       // +1 for the Auto-detect row
    for (int32_t i = 0; i < d; i++) s.vehSel = (uint8_t)((s.vehSel + 1) % n);
    for (int32_t i = 0; i > d; i--) s.vehSel = (uint8_t)((s.vehSel + n - 1) % n);
    if (d) s.listTop = (uint8_t)listFollow(s.listTop, s.vehSel);
    if (ev == EncEvent::PressLong)  s.view = View::Menu;                 // cancel, no change
    if (ev == EncEvent::PressShort) {                                    // select + reboot
      g_vehCommitSel = s.vehSel;
      g_vehCommitReq = true;
      s.view = View::Menu;
    }
  } else if (s.view == View::TankPick) {
    for (int32_t i = 0; i < d; i++) tankPickMove(s.tank, +1);
    for (int32_t i = 0; i > d; i--) tankPickMove(s.tank, -1);
    if (d) s.listTop = (uint8_t)listFollow(s.listTop, s.tank.sel);
    // Long press always backs out, including out of Custom's edit mode, so
    // there is a way to abandon a half-typed value without committing it.
    if (ev == EncEvent::PressLong)  { s.tank.editing = false; s.view = View::Menu; }
    if (ev == EncEvent::PressShort) {
      float gal = 0.0f;
      // Custom's first press only opens the value editor — the picker stays up
      // until tankPickActivate reports a real commit.
      if (tankPickActivate(s.tank, gal)) {
        g_tankCommitGal = gal;
        g_tankCommitReq = true;
        s.view = View::Menu;
      }
    }
  } else if (s.view == View::GpsStatus) {
    // Stays open until pressed (turning does nothing), then back to the menu.
    if (ev == EncEvent::PressShort) {
      s.view = View::Menu;
    }
    if (ev == EncEvent::PressLong) s.view = View::Menu;
  } else if (s.view == View::AskUpdate) {                 // "Update the camera list?" at start-up
    if (ev == EncEvent::PressShort) {
      g_menuAction = MenuAction::UpdateCameras;
      s.view = View::Quad;
    } else if (d != 0 || ev == EncEvent::PressLong) s.view = View::Quad;   // not now
  } else {                                                // Quad, Focus, Cameras
    const int32_t step = logic.paced(d, now);             // a fast spin must not jump whole pages
    if (step > 0) nav::cursorNext(s);                     // CW / right = next stat
    if (step < 0) nav::cursorPrev(s);                     // CCW / left = prev stat
    if (ev == EncEvent::PressShort) {
      if (ui::alarmShown()) ui::ackAlarm();               // dismiss the alarm overlay
      else                  nav::press(s);                // else normal Focus / back nav
    }
    if (ev == EncEvent::PressLong) { menuReset(s.menu); nav::openMenu(s); }
  }
  portEXIT_CRITICAL(&navMux);

  if (saveReq) rtcWrite(toSave);   // I2C write outside the critical section (core 0)
}

void serviceRtc(NavState& s) {
  portENTER_CRITICAL(&navMux);
  const bool want = g_rtcReq == RtcReq::Pending;
  const DateTime t = g_rtcWant;
  portEXIT_CRITICAL(&navMux);
  static uint32_t lastRtc = 0;
  if (want) {
    const bool ok = rtcWrite(t);     // I2C, outside the critical section
    portENTER_CRITICAL(&navMux);
    g_rtcReq = ok ? RtcReq::Ok : RtcReq::Failed;
    if (ok) { s.rtcNow = t; s.rtcValid = true; }
    portEXIT_CRITICAL(&navMux);
    return;
  }
  if (millis() - lastRtc < 1000) return;
  lastRtc = millis();
  DateTime dt;
  if (!rtcRead(dt)) return;          // sticky: a glitch keeps the cached clock
  portENTER_CRITICAL(&navMux);
  s.rtcNow = dt;
  s.rtcValid = true;
  portEXIT_CRITICAL(&navMux);
}

void requestRtcSet(const DateTime& t) {
  portENTER_CRITICAL(&navMux);
  g_rtcWant = t;
  g_rtcReq = RtcReq::Pending;
  portEXIT_CRITICAL(&navMux);
}

bool setRtcAndWait(const DateTime& t) {
  requestRtcSet(t);
  for (int i = 0; i < 100; i++) {
    delay(10);
    portENTER_CRITICAL(&navMux);
    const RtcReq r = g_rtcReq;
    portEXIT_CRITICAL(&navMux);
    if (r != RtcReq::Pending) return r == RtcReq::Ok;
  }
  return false;
}

// One-shot: returns the latest menu action queued by the core-0 task, then clears.
MenuAction consumeMenuAction() {
  portENTER_CRITICAL(&navMux);
  MenuAction a = g_menuAction;
  g_menuAction = MenuAction::None;
  portEXIT_CRITICAL(&navMux);
  return a;
}

// One-shot: true (with the chosen registry index in `sel`) if the vehicle
// picker was just committed on core 0; clears the request. loop() (core 1)
// uses this to write settings.vehicleKey + saveSettings + ESP.restart().
bool consumeVehicleCommit(uint8_t& sel) {
  portENTER_CRITICAL(&navMux);
  bool req = g_vehCommitReq;
  sel = g_vehCommitSel;
  g_vehCommitReq = false;
  portEXIT_CRITICAL(&navMux);
  return req;
}

// One-shot: true (with the chosen capacity in `gal`, 0 = clear the override) if
// the fuel-tank picker was just committed on core 0. loop() (core 1) performs
// the setTankOverride + saveSettings. NO reboot, unlike the vehicle picker:
// the capacity feeds a derived readout that is recomputed every poll, so it
// takes effect on the next tick.
bool consumeTankCommit(float& gal) {
  portENTER_CRITICAL(&navMux);
  bool req = g_tankCommitReq;
  gal = g_tankCommitGal;
  g_tankCommitReq = false;
  portEXIT_CRITICAL(&navMux);
  return req;
}

// Push from main.cpp (core 1): the effective capacity the tank picker should
// seed its cursor to. Same no-locking rationale as setVehiclePickSeed below.
void setTankPickSeed(float gal) { g_tankPickSeed = gal; }

// One-shot-per-loop push from main.cpp (core 1): the row the Pick Vehicle
// cursor should seed to next time it opens (0 = Auto-detect, i>0 = registry
// profile i-1, matching s.vehSel's row numbering). No locking needed — a
// single volatile byte written by one core and read by the other; a torn
// read/write race just costs one stale-seed tick, never a wrong commit.
void setVehiclePickSeed(uint8_t s) { g_vehPickSeed = s; }

bool present() { return g_present; }
bool touchFound() { return g_touch; }
void setTouchPages(bool on) { g_touchPages = on; }
void setCard(bool shown) { if (shown && !g_card) g_cardTap = false; g_card = shown; }
bool consumeCardTap() { const bool t = g_cardTap; g_cardTap = false; return t; }

void lockNav()   { portENTER_CRITICAL(&navMux); }
void unlockNav() { portEXIT_CRITICAL(&navMux); }

}  // namespace buttonInput
