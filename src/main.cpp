#include <Arduino.h>
#include <cstring>
#include <esp_ota_ops.h>   // esp_ota_mark_app_valid_cancel_rollback()
#include <esp_task_wdt.h>  // esp_task_wdt_reconfigure() — see the TWDT note in setup()
#include <esp_system.h>    // esp_reset_reason()
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>   // uxTaskGetStackHighWaterMark(), TaskHandle_t
#include <Preferences.h>
#include "stack_watch.h"
#include "display.h"
#include "ui.h"
#include "obd_source.h"
#include "mock_obd_source.h"
#include "ble_obd_source.h"
#include "button_input.h"
#include "history.h"
#include "settings.h"
#include "settings_menu.h"
#include "sd_log.h"
#include "wdt_kick.h"
#include "board_caps.h"
#include "ota_portal.h"
#include "ota_update.h"
#include "fw_upload.h"
#include "fw_git.h"
#include "boot_banner.h"
#include "vehicle_active.h"
#include "vehicle_registry.h"
#include "pid_decode.h"        // effectiveTankGal — the mock build gets it no other way
#include "vin.h"
#include "gps/camera_update.h"
#include "gps/gps_app.h"       // clock, location and cameras from an optional GPS
#include "gps/gps_input.h"
#include "gps/gps_policy.h"    // nextCamRange
#ifndef FW_DATE
#define FW_DATE __DATE__
#endif
#ifndef OTA_ENV
#define OTA_ENV "n/a"
#endif

// --- Arduino loop task stack size -------------------------------------------
// Overrides the core's WEAK getArduinoLoopTaskStackSize()
// (framework-arduinoespressif32/cores/esp32/main.cpp:39-41), which the core
// calls once when it creates loopTask. A strong definition here wins at link
// time, so this needs no sdkconfig change and no Arduino-as-IDF-component
// migration — the route previously believed to be the only one.
//
// WHY 16384 (was 8192): otaCheckUpdate() runs inline on this task, and 4 KB of
// locals plus the TLS handshake already overflowed the 8 KB default once in the
// field — a panic-reboot with nothing in the log (see the s_buf comment in
// ota_update.cpp). Hoisting that buffer to static fixed the symptom and left no
// margin anyone had measured. This is roughly 2x the known-bad footprint; the
// StackWatch instrumentation added alongside it replaces the estimate with a
// measurement.
//
// MUST be C++ linkage — the core's symbol is mangled
// (_Z27getArduinoLoopTaskStackSizev). Wrapping this in extern "C" defines a
// DIFFERENT symbol, the weak one stays selected, and the stack silently stays
// at 8 KB. Verify with nm after building: the symbol must read T, not W.
//
// Costs 8 KB of internal SRAM for the whole uptime — task stacks are not
// reclaimed when idle. The [BOOT] banner's heap figure shows the real delta.
size_t getArduinoLoopTaskStackSize(void) { return 16384; }

#if !MOCK_OBD
// Roll back a freshly installed image that does not survive its first 20 s.
//
// The core's initArduino() approves the image before setup() even runs unless
// this returns true, so the 20 s check in loop() never had anything to decide.
// C linkage: the core's weak definition is in a .c file. Verify with nm after
// building: the symbol must read T, not W. Not in mock builds, which have no
// loop() check and would be rolled back on every restart.
extern "C" bool verifyRollbackLater() { return true; }

// Approve the running image. Also called before every DELIBERATE restart: until
// the image is approved, the bootloader takes any restart for a crash and goes
// back to the old version. The watchdog restart must not call this.
static void confirmRunningImage() {
  static bool done = false;
  if (done) return;
  done = true;
  esp_ota_mark_app_valid_cancel_rollback();
  Serial.println("[OTA] running image marked valid (rollback cancelled)");
}
#else
static void confirmRunningImage() {}
#endif

// Unknown/empty registry key (fresh device) falls back to the Generic profile.
extern const VehicleProfile GENERIC_PROFILE;

static GaugeSet gauges;
static NavState navState;
#if MOCK_OBD
static MockObdSource g_obd;   // bench: synthetic data (safe-band default)
#else
static BleObdSource g_obd;    // CrowPanel S3: live OBD over BLE (vLinker MS)
#endif
static Settings settings;            // persisted display settings (NVS)
static Theme    theme = Theme::Day;
static HistorySet history;           // rolling 5-min per-stat samples for the Focus graph
static uint32_t g_forgetMsgUntil = 0;// show "Adapter forgotten" until this millis() (0 = off)

#if HAS_KNOB_MENU
namespace buttonInput { MenuAction consumeMenuAction(); bool consumeVehicleCommit(uint8_t& sel); void setVehiclePickSeed(uint8_t s);
                        bool consumeTankCommit(float& gal); void setTankPickSeed(float gal); }
#endif

// Two core-0 tasks, split so a blocking OBD connect can't freeze the encoder.
// inputTask runs at HIGHER priority than obdTask: while obdTask is parked in the
// 6 s BLE scan (blocked on a semaphore) the scheduler runs inputTask freely, and
// the higher-priority inputTask still preempts on its 3 ms tick. So the knob
// (and the "hold for settings" menu) stay
// responsive whether disconnected, scanning, or reconnecting. Both stay on core 0
// to keep BT/ELM work off the LVGL render core (core 1). navState is shared with
// core 1 under navMux; applyReadings()/latest() stay safe as before.
static void inputTaskCore0(void* /*arg*/) {
  for (;;) {
    buttonInput::update(navState);   // encoder / buttons -> navState (under navMux)
    buttonInput::serviceRtc(navState);   // outside update(), which stops early with no knob
    gpsInput::poll();
    vTaskDelay(pdMS_TO_TICKS(3));
  }
}

// Heartbeat stamped each obd loop. The core-1 render loop (always alive) watches it
// and reboots if it freezes — a hang backstop for the blocking BLE connect, since the
// core-0 task WDT is disabled. Written core 0, read core 1.
static volatile uint32_t g_obdHeartbeat = 0;

// True while the OTA portal / update check owns the WiFi + screen (core 1).
// The core-0 OBD task idles (but keeps its heartbeat alive) so nothing else
// touches the radio; both flows end in ESP.restart(), so there is no resume path.
static volatile bool g_suspendObd = false;
static volatile bool g_obdIdle = false;   // the task's answer: it has left poll() and will not return to it

// Kick from long synchronous core-0 diagnostics (the 'x' scan / 'g' probe run
// hundreds of probes inside ONE poll(); see wdt_kick.h) so a slow-but-healthy
// sweep against a quiet ECU isn't mistaken for a hang and rebooted mid-scan.
void obdWatchdogKick() { g_obdHeartbeat = millis(); }

static void obdTaskCore0(void* /*arg*/) {
  for (;;) {
    g_obdHeartbeat = millis();
    if (g_suspendObd) { g_obdIdle = true; vTaskDelay(pdMS_TO_TICKS(100)); continue; }   // OTA owns WiFi
    g_obd.poll(millis());   // drives BT connect + ELM queries (may block while connecting)
#if HAS_SD_LOG
    // CSV logging (core 0). Wall-clock from the input task's cached RTC, under navMux.
    DateTime rtc; bool rtcOk;
    buttonInput::lockNav(); rtc = navState.rtcNow; rtcOk = navState.rtcValid; buttonInput::unlockNav();
    ObdReadings r = g_obd.latest();   // by-value snapshot (safe vs core-1 latest() calls)
    logTick(r.linkUp, settings.logging, rtc, rtcOk, millis(), r.v, r.valid);
#endif
    vTaskDelay(pdMS_TO_TICKS(3));
  }
}

// Stop OBD for good and wait until the task has really stopped (core 1). A fixed
// 150 ms wait used to stand here, but a poll() that is searching for the adapter
// takes seconds: freeing the BLE stack under it crashed the board. False = it did
// not stop in time, and the caller must not touch BLE.
static bool suspendObd(void (*pump)(const char*)) {
  g_suspendObd = true;
#if defined(BLE_OBD) && !defined(MOCK_OBD)
  g_obd.requestStop();
#endif
  // Normally well under a second; a connect in progress can take 4 s. The limit is
  // for a call that never returns.
  const uint32_t t0 = millis();
  while (!g_obdIdle && millis() - t0 < 20000) { pump("Stopping OBD..."); delay(20); }
  Serial.printf("[OBD] %s after %u ms\n", g_obdIdle ? "stopped" : "NOT stopped", (unsigned)(millis() - t0));
  return g_obdIdle;
}

// Handles for the stack instrumentation. loopTaskHandle is a real global in the
// Arduino core (cores/esp32/main.cpp:23) that no public header declares, so we
// declare it ourselves; nm shows it unmangled ("B loopTaskHandle"), which is why
// a plain C++ extern resolves it without extern "C".
extern TaskHandle_t loopTaskHandle;
static TaskHandle_t s_inputTask = nullptr;
static TaskHandle_t s_obdTask   = nullptr;
static StackWatch   g_stackWatch;

// One reading of every task's minimum-ever free stack.
//
// uxTaskGetStackHighWaterMark() returns BYTES on ESP-IDF (not words as in
// vanilla FreeRTOS) and is CUMULATIVE — the kernel maintains it by painting the
// stack, so it reports the smallest free space there has ever been, not an
// instantaneous reading. That is why sampling from loop() still captures the
// TLS handshake peak even though loop() is blocked inside otaCheckUpdate()
// while the handshake runs.
static StackMins sampleStacks() {
  StackMins m;
  if (loopTaskHandle) m.loopFree  = (uint32_t)uxTaskGetStackHighWaterMark(loopTaskHandle);
  if (s_obdTask)      m.obdFree   = (uint32_t)uxTaskGetStackHighWaterMark(s_obdTask);
  if (s_inputTask)    m.inputFree = (uint32_t)uxTaskGetStackHighWaterMark(s_inputTask);
  return m;
}

// Stack minima live in the existing "obd" NVS namespace. Keys are deliberately
// short (NVS keys are capped at 15 chars) and distinct from the settings keys
// night/nightm/bright/metric/log/vehkey/bleaddr/bletype/appass.
//
// "swgit" holds the FW_GIT of the build that wrote swloop/swobd/swinput.
// mins_ is monotonically non-increasing (minOf() only ever lowers), so
// without this a low measured under an OLD, possibly buggy, binary would
// survive forever and misreport the CURRENTLY running image's headroom —
// the card would show what the stack once was, never what it is now. On a
// build mismatch (including "never written") loadStackMins() reports all
// three fields as never-written, so seed() starts this build's record fresh.
static void loadStackMins(StackMins& m) {
  Preferences p;
  p.begin("obd", true);                 // read-only
  String storedGit = p.getString("swgit", "");
  bool sameBuild = storedGit == FW_GIT;
  m.loopFree  = sameBuild ? p.getUInt("swloop",  0) : 0;   // 0 = never written
  m.obdFree   = sameBuild ? p.getUInt("swobd",   0) : 0;
  m.inputFree = sameBuild ? p.getUInt("swinput", 0) : 0;
  p.end();
}

static void saveStackMins(const StackMins& m) {
  Preferences p;
  p.begin("obd", false);
  if (m.loopFree  != STACK_UNSET) p.putUInt("swloop",  m.loopFree);
  if (m.obdFree   != STACK_UNSET) p.putUInt("swobd",   m.obdFree);
  if (m.inputFree != STACK_UNSET) p.putUInt("swinput", m.inputFree);
  // Stamp the identity that wrote these so a later loadStackMins() on a
  // different build discards them instead of keeping a stale low forever.
  p.putString("swgit", FW_GIT);
  p.end();
}

// Sample, then write only if the watcher says this low is worth the flash.
static void persistStackMins(uint32_t nowMs) {
  if (g_stackWatch.update(sampleStacks(), nowMs)) {
    saveStackMins(g_stackWatch.mins());
    g_stackWatch.markPersisted(nowMs);
  }
}

// Unconditional stack-minima persist for the moment right before a reboot,
// when the just-recorded high-water mark (TLS handshake / VIN read peak) is
// the freshest it will ever be — the drop threshold and rate limit exist to
// bound ROUTINE writes, not to gate the one sample that matters most.
//
// Two call sites, both about to reboot:
//   - the CheckUpdate menu handler below, for every otaCheckUpdate() exit
//     that returns normally (no WiFi, join failed, up to date, download
//     failed) — control resumes here and this runs exactly once.
//   - otaCheckUpdate() itself (src/ota_update.cpp), on its SUCCESS path,
//     immediately before its own internal ESP.restart(). That restart never
//     returns to the caller, so this runs there instead, and the call below
//     is not reached a second time for that path. See the extern
//     declaration in ota_update.cpp.
void otaPersistStackMins() {
  g_stackWatch.update(sampleStacks(), millis());
  saveStackMins(g_stackWatch.mins());
  g_stackWatch.markPersisted(millis());
  Serial.printf("[STACK] loop=%u obd=%u input=%u free bytes (min)\n",
                (unsigned)g_stackWatch.mins().loopFree,
                (unsigned)g_stackWatch.mins().obdFree,
                (unsigned)g_stackWatch.mins().inputFree);
}

void setup() {
  Serial.begin(115200);
  display::begin();
  // Select the profile BEFORE g_obd.begin(): the source's begin() builds its
  // query schedule from the active profile, so g_activeProfile must be set first.
  loadSettings(settings);
  g_activeProfile = profileForKey(settings.vehicleKey);
  if (!g_activeProfile) {
    // An unresolvable key (renamed/removed profile, or corrupted NVS) falls back
    // to Generic. Clear the stale key rather than leaving it persisted: it no
    // longer describes the running profile, it makes the Pick-Vehicle cursor seed
    // to a vehicle that isn't active, and leaving vehicleAuto's lock semantics
    // hanging off a dead key is worse than re-detecting on the next connect.
    if (settings.vehicleKey[0]) {
      Serial.printf("[PROFILE] key '%s' did not resolve — falling back to Generic\n",
                    settings.vehicleKey);
      settings.vehicleKey[0] = '\0';
      saveSettings(settings);
    }
    g_activeProfile = &GENERIC_PROFILE;
  }
  g_obd.begin();
#if !HAS_RTC
  // No clock -> Auto can't resolve; pin the mode to the persisted theme so the
  // menu shows ON/OFF (cycleNightMode also never offers Auto on this board).
  if (settings.nightMode == NIGHT_AUTO)
    settings.nightMode = settings.night ? NIGHT_NIGHT : NIGHT_DAY;
#endif
  theme = settings.night ? Theme::Night : Theme::Day;
  display::setBacklight(settings.brightnessPct);
  ui::begin(settings);
  gpsApp::begin(settings);   // after ui::begin()
  gpsInput::begin();         // GPS UART; harmless with no GPS fitted
  buttonInput::begin();  // bring up the Modulino encoder on I2C, or the touch panel if absent
  if (buttonInput::touchMode()) ui::setTouchMode();
#if HAS_SD_LOG
  sdBegin();             // init microSD (HSPI) for CSV logging
#endif

#if !MOCK_OBD
  // A real connect() can block core 0 for several seconds; that starves the
  // IDLE0 task so it can't feed the task watchdog → panic/reboot loop. So core 0's
  // idle task must stop being watched.
  //
  // DO NOT use disableCore0WDT() here. It calls esp_task_wdt_delete(IDLE0), which
  // on IDF 5.x unsubscribes the task but leaves the TWDT's idle HOOK installed.
  // The hook then calls esp_task_wdt_reset() for a task that is no longer
  // subscribed, on every idle tick, and IDF logs an error each time:
  //   E (nnnn) task_wdt: esp_task_wdt_reset(705): task not found
  // At idle-tick rates that saturates the 115200 UART and burns enough CPU in the
  // logging path to push OBD replies past their 400 ms window — the link comes up
  // and every gauge stays blank. That is exactly how v0.1.1 failed in the field.
  // On IDF 4.4 (Arduino core 2.x) the same call was quiet, which is why this only
  // appeared after the core 3.1.3 migration.
  //
  // The supported IDF 5 way is to reconfigure the TWDT with an empty
  // idle_core_mask, which removes the hook as well as the subscription.
  {
    esp_task_wdt_config_t twdt = {
      .timeout_ms     = 60000,   // generous: our own 240 s heartbeat watchdog in
                                 // loop() is the real hang backstop (see below)
      .idle_core_mask = 0,       // watch NEITHER idle task -> no hook, no spam
      .trigger_panic  = false,
    };
    esp_err_t rc = esp_task_wdt_reconfigure(&twdt);
    if (rc != ESP_OK) Serial.printf("[WDT] reconfigure failed: %d\n", (int)rc);
  }
#endif

  // Input + OBD as separate core-0 tasks; input at higher priority (2 vs 1) so a
  // blocking connect can't starve the encoder. LVGL render stays on core 1 (loop).
  xTaskCreatePinnedToCore(inputTaskCore0, "input_core0", 4096, nullptr, 2, &s_inputTask, 0);
  // 8192 (was 4096): the VIN read on connect (readVinOverIo -> parseVinReply,
  // std::string/vector parsing with exception-cleanup frames) runs on top of the
  // already-deep BLE-connect path and overflowed a 4096-byte stack, crashing
  // obd_core0 in a boot loop (v1.3.0). Bytes on esp32-arduino.
  xTaskCreatePinnedToCore(obdTaskCore0,   "obd_core0",   8192, nullptr, 1, &s_obdTask,   0);

  // Restore the persisted low-water marks so a reboot does not reset the record.
  {
    StackMins stored;
    loadStackMins(stored);
    g_stackWatch.seed(stored);
  }

  // Identity banner — the only thing setup() prints on the success path.
  // Emitted last so `heap` reflects the real post-allocation figure, which is
  // what makes it useful as a static-bloat tripwire.
  //
  // On this board Serial is the native USB CDC (ARDUINO_USB_CDC_ON_BOOT=1), so
  // this lands on /dev/ttyACM*, NOT on the CH340 UART bridge.
  {
    BootInfo bi;
    bi.env         = OTA_ENV;
    bi.version     = FW_VERSION;
    bi.git         = FW_GIT;
    bi.profileKey  = settings.vehicleKey;   // "" when Generic is the fallback
    bi.psramBytes  = ESP.getPsramSize();
    bi.flashBytes  = ESP.getFlashChipSize();
    bi.resetReason = (int)esp_reset_reason();
    bi.freeHeap    = ESP.getFreeHeap();
    char line[192];
    formatBootBanner(bi, line, sizeof line);
    Serial.println(line);
  }
}

// Cycle the night tri-state (Auto -> Day -> Night; no Auto without an RTC) —
// shared by the serial 'n' key and the settings-menu action (suffix labels the
// source in the log line). The theme itself is applied by the per-tick
// resolver in loop(), which is the SINGLE place the active theme changes.
static void applyNightCycle(const char* suffix) {
  cycleNightMode(settings, HAS_RTC && geoValid(settings.geo));
  saveSettings(settings);
  Serial.printf("[THEME] mode=%s%s\n", nightModeLabel(settings), suffix);
}

// Shown on the status card while View::AskUpdate is open.
static void showAskUpdate() {
  char date[12], v[192];
  gpsApp::cameraDate(date, sizeof date);
  snprintf(v, sizeof v, "Update the camera list?\n\nYours is from %s.\nNeeds WiFi. OBD stops for\na few minutes.\n\n"
           "press: update   turn: not now", date);
  ui::showStatus(v, theme);
}

void loop() {
  uint32_t now = millis();

#if !MOCK_OBD
  // OTA rollback confirm: once the firmware has run stably for 20 s (booted and
  // looping without a crash-reboot), mark the running image valid so the
  // bootloader keeps it. A freshly-OTA'd image that crashes before this is rolled
  // back to the previous partition on the next boot (needs the IDF bootloader
  // rollback config; harmless no-op otherwise, and on a non-pending image).
  if (now > 20000) confirmRunningImage();
#endif

#if !MOCK_OBD
  // Software watchdog: core 1 reboots if the core-0 OBD task freezes (e.g. a wedged
  // NimBLE call that never returns) — the backstop for the disabled core-0 task WDT.
  // Window = 240s. A single connectAndSetup round is NOT bounded by 6s scan + 12x4s:
  // in a busy RF environment it GATT-connects to random devices and attempts bonding
  // (each can take many seconds), so a legitimate round can exceed 90s (bench-observed
  // false restarts at 90s with no adapter present). 240s still catches a true hang —
  // a call that never returns — while clearing the real worst-case connect round.
  // obdHeartbeatStalled() rather than an inline unsigned compare: `now` was
  // sampled at the top of loop() and is already stale by the time we get here
  // (the OTA mark-valid above is a blocking flash write), so the heartbeat can
  // legitimately be NEWER than `now`. See wdt_kick.h — the unsigned form
  // underflowed and rebooted healthy boards at ~20 s.
  if (obdHeartbeatStalled(now, g_obdHeartbeat, 240000)) {
    // Say WHERE it stalled, not just that it did. A bare "OBD task stalled"
    // sends the next person hunting the whole core-0 path; the phase narrows it
    // to one of scan / connect / GATT-init / polling immediately. This is
    // printed from core 1 about core-0 state, so the values are a snapshot and
    // may be a few ms stale — which is irrelevant next to a 240 s stall, and far
    // better than no evidence at all. It cost a full debugging session to
    // establish this by other means once.
    ConnStatus cs = g_obd.connStatus();
    Serial.printf("[WDT] OBD task stalled %lus in phase %s (%lus in phase, "
                  "%u connect attempts) — restarting\n",
                  (unsigned long)((now - g_obdHeartbeat) / 1000),
                  connPhaseName(cs.phase),
                  (unsigned long)((now - cs.sinceMs) / 1000),
                  (unsigned)cs.attempts);
    delay(50);
    ESP.restart();
  }
#endif

  // Sample every task's stack low-water mark every 5 s; StackWatch decides
  // whether the new reading is a low worth a flash write. Unconditional (not
  // gated by MOCK_OBD/HAS_KNOB_MENU) — inputTaskCore0 and obdTaskCore0 run on
  // every build variant.
  {
    static uint32_t lastStackSample = 0;
    if ((int32_t)(now - (lastStackSample + 5000)) >= 0) {
      lastStackSample = now;
      persistStackMins(now);
    }
  }

  // Serial key handler:
  //   'n' → toggle Day/Night theme + backlight
  //   's' → toggle mock safe-bands (no alarms) vs alarm-sweep  [MOCK_OBD only]
  //   'e' 'x' 'd' 'g' → vehicle bring-up probes    [OBD_DEV_CONSOLE builds only]
  //
  // NOTHING HERE MAY BE DESTRUCTIVE OR LONG-RUNNING ON A SHIPPED BUILD (F-11).
  // This console is unauthenticated: anything reachable from it is reachable by
  // anyone who can touch the USB port. Two categories were removed from the
  // stock image rather than gated behind a prompt, because a prompt stops an
  // accident, not an attacker:
  //
  //   * 'f'/'p' (forget adapter / re-pair) are GONE. Wiping the stored bond
  //     reopens the BLE trust-on-first-use window, which is the one thing here
  //     with a real security consequence — a clone present during that window
  //     can bond and then feed fabricated readings. Settings → Forget adapter
  //     already does this from the knob, which needs physical presence at the
  //     dash and shows an on-screen confirmation.
  //   * the probe/scan keys are compiled out unless OBD_DEV_CONSOLE is set.
  //     'x' alone sweeps 544 PIDs and monopolises the OBD link for minutes, so
  //     on a moving vehicle it is a denial of the gauges. They exist for
  //     bringing up a new vehicle, which is a bench activity — build
  //     `crowpanel_obd_dev` for that.
  //
  // During pairing, core 0 (via poll()/doPairing()) owns the console.  Stand
  // down here so we don't race on Serial.read() while doPairing() blocks on
  // user input.
#if !MOCK_OBD
  if (g_obd.pairing()) {
    // doPairing() is running on this core and owns the console — skip.
  } else
#endif
  if (Serial.available()) {
    char k = Serial.read();
    if (k == 'n') {
      applyNightCycle("");
    }
#if MOCK_OBD
    else if (k == 's') {
      g_obd.setSafeMode(!g_obd.safeMode());
      Serial.printf("[MOCK] %s\n", g_obd.safeMode() ? "safe bands (no alarms)" : "alarm sweep");
    }
#else
    // No 'f'/'p' here — see the F-11 note above. Forget adapter lives in the
    // settings menu, where it needs the knob and confirms on screen.
#if defined(BLE_OBD) && defined(OBD_DEV_CONSOLE)
    else if (k == 'e') {
      Serial.println("[OBD] EGT/DPF raw-reply dump requested");
      g_obd.requestDiag();
    }
    else if (k == 'x') {
      Serial.println("[OBD] enhanced-PID range scan requested");
      g_obd.requestScan();
    }
    else if (k == 'd') {
      Serial.println("[OBD] DEF candidate PID dump requested");
      g_obd.requestDefProbe();
    }
    else if (k == 'g') {
      Serial.println("[OBD] gear/oil live probe requested");
      g_obd.requestGearOilProbe();
    }
#endif
#endif
  }

  // Effective diesel tank capacity -> core 0, which computes DIESEL FILL.
  // UNCONDITIONAL, deliberately outside the knob-menu guard below: a board with
  // no settings menu still has a vehicle profile, and a profile that knows its
  // own tank (the Sierra's 24 gal) must feed DIESEL FILL there too. Only the
  // picker's seed and commit need the knob.
  //
  // Recomputed every loop rather than cached on change: the active profile can
  // switch under VIN auto-detect with no settings write to hang a cache
  // invalidation on, and this is a strcmp over a seven-entry registry.
  const char* tankKey = profileKeyFor(&VEHICLE);
  const float tankEff = effectiveTankGal(tankOverrideFor(settings, tankKey),
                                         VEHICLE.dieselTankGal);
  g_obd.setDieselTankGal(tankEff);

#if HAS_KNOB_MENU
  // Encoder menu actions (core 0 queues; apply here on core 1).
  MenuAction menuAct = buttonInput::consumeMenuAction();
  switch (menuAct) {
    case MenuAction::ToggleNight:
      applyNightCycle(" (knob)");
      break;
    case MenuAction::CycleBrightness:
      settings.brightnessPct = nextBrightness(settings.brightnessPct);
      display::setBacklight(settings.brightnessPct);
      saveSettings(settings);
      Serial.printf("[BRIGHT] %u%%\n", (unsigned)settings.brightnessPct);
      break;
    case MenuAction::ToggleUnits:
      settings.metric = !settings.metric;
      saveSettings(settings);
      Serial.printf("[UNITS] %s\n", settings.metric ? "metric" : "imperial");
      break;
    case MenuAction::CycleCameraRange:
      settings.camRange = nextCamRange(settings.camRange);
      saveSettings(settings);
      break;
    case MenuAction::ToggleLocation:
      if (settings.geoAuto && !geoValid(settings.geo)) break;   // nothing typed in to switch to
      settings.geoAuto = !settings.geoAuto;
      saveSettings(settings);
      Serial.printf("[GPS] location %s\n", settings.geoAuto ? "auto" : "manual");
      break;
    case MenuAction::ToggleLogging:
      settings.logging = !settings.logging;
      saveSettings(settings);
      Serial.printf("[LOG] %s\n", settings.logging ? "on" : "off");
      break;
    case MenuAction::ResetTrip:
#if !MOCK_OBD
      g_obd.resetTrip();   // all live sources (classic/BLE/WiFi) marshal to core 0
#endif
      Serial.println("[TRIP] reset");
      break;
    case MenuAction::ForgetAdapter:
#if !MOCK_OBD
      g_obd.forget();
#endif
      g_forgetMsgUntil = millis() + 4000;   // on-screen confirmation while it rescans
      Serial.println("[OBD] forget (menu)");
      break;
#if HAS_OTA
    case MenuAction::OpenWifiSetup:
    case MenuAction::UpdateCameras:
    case MenuAction::UpdateFile:
    case MenuAction::CheckUpdate: {
      // These flows run BLOCKING here on core 1 (they own the screen anyway)
      // with the OBD task idled so nothing else touches the WiFi radio. The
      // pump keeps LVGL served so status text actually paints. They all end
      // in a restart — the cleanest way back to a normal radio/OBD state
      // (the knob's WiFi must rejoin the adapter's AP from scratch anyway).
      confirmRunningImage();               // they end in a restart, maybe within 20 s of boot
      ui::hideMenu();
      buttonInput::setCard(true);          // for good: the screen is ours until the restart
      auto pump = [](const char* msg) { ui::showStatus(msg, theme); display::tick(); };
      if (!suspendObd(pump)) {             // never free the BLE stack while it is in use
        pump("OBD is busy\nRestarting. Please try again");
        delay(3000);
        ESP.restart();
      }
#if defined(BLE_OBD) && !defined(MOCK_OBD)
      // Suspending the OBD task stops POLLING, not the BLE stack: NimBLE stays
      // initialised and keeps scanning/connecting underneath the TLS handshake,
      // which on the truck left mbedTLS unable to allocate (-32512). Free it —
      // safe here because the task above is idled and this case always ends in
      // ESP.restart(), which brings BLE back clean.
      g_obd.shutdownForOta();
#endif
      if (menuAct == MenuAction::OpenWifiSetup) {
        otaPortalRun(pump);
      } else if (menuAct == MenuAction::UpdateCameras) {
        cameraUpdate(pump);
      } else if (menuAct == MenuAction::UpdateFile) {
        fwUploadRun(pump);
      } else {
        // otaCheckUpdate() reboots itself internally on SUCCESS (and calls
        // otaPersistStackMins() there before doing so — see that function's
        // comment). Every OTHER exit (no WiFi, join failed, up to date,
        // download failed) returns normally, and control resumes here.
        otaCheckUpdate(pump, settings.geo);
      }
      Serial.println("[OTA] flow done — restarting");
      // Reached for OpenWifiSetup, UpdateCameras and UpdateFile always, and for CheckUpdate on every exit
      // except the internal-restart SUCCESS path (see above) — so this is
      // the one-and-only persist call for those paths, same helper the
      // success path uses.
      otaPersistStackMins();
      delay(100);
      ESP.restart();
      break;                               // unreachable
    }
    case MenuAction::ShowVersion: {
      // Blocking ~4s info card (freed the menu footer line for row space).
      // 192 (was 128): the two stack lines below overflow a 128-byte buffer,
      // and snprintf would truncate them silently.
      char v[192];
      const StackMins& sm = g_stackWatch.mins();
      // 80: sized for the declared type's worst case, not the values a real
      // board reports. Three uint32_t fields at UINT32_MAX (10 digits each)
      // plus the "stack free (min), bytes" heading and per-field labels is
      // ~74 bytes; 80 leaves headroom without relying on real stacks staying
      // small (4-5 digits today).
      char stk[80];
      // Check every field independently rather than gating all three off
      // loopFree alone. Today all three tasks are created before seed() and
      // before loop() starts, so they leave STACK_UNSET together -- but that
      // is an invariant of task-creation order, not a guarantee. If task
      // creation ever became conditional or deferred, a single-field check
      // would print a stale STACK_UNSET (4294967295) as a real obd/input
      // reading. Render "--" per unmeasured field instead, so a single
      // not-yet-measured task reads as unmeasured rather than as a bogus
      // huge number.
      if (sm.loopFree == STACK_UNSET && sm.obdFree == STACK_UNSET && sm.inputFree == STACK_UNSET) {
        snprintf(stk, sizeof stk, "stack free: measuring...");
      } else {
        char loopStr[12], obdStr[12], inputStr[12];
        if (sm.loopFree == STACK_UNSET)  snprintf(loopStr,  sizeof loopStr,  "--");
        else                             snprintf(loopStr,  sizeof loopStr,  "%u", (unsigned)sm.loopFree);
        if (sm.obdFree == STACK_UNSET)   snprintf(obdStr,   sizeof obdStr,   "--");
        else                             snprintf(obdStr,   sizeof obdStr,   "%u", (unsigned)sm.obdFree);
        if (sm.inputFree == STACK_UNSET) snprintf(inputStr, sizeof inputStr, "--");
        else                             snprintf(inputStr, sizeof inputStr, "%u", (unsigned)sm.inputFree);
        // ", bytes" on the heading spells out the unit -- the Serial log
        // line already says "free bytes (min)"; a bare number on a card
        // read at arm's length in a moving vehicle is otherwise ambiguous.
        snprintf(stk, sizeof stk, "stack free (min), bytes\n loop %s  obd %s  input %s",
                 loopStr, obdStr, inputStr);
      }
      snprintf(v, sizeof v, "VERSION\n\nbuild %s\n%s\nenv %s\nOTA: obd-gauge-cluster\n\n%s",
               FW_DATE, FW_VERSION, OTA_ENV, stk);
      ui::hideMenu();
      buttonInput::setCard(true);          // until the next frame is drawn
      // Not longer: alarms are not checked while it shows. By touch, a tap closes it.
      uint32_t t0 = millis();
      while ((int32_t)(millis() - (t0 + 4000)) < 0 && !buttonInput::consumeCardTap()) {
        ui::showStatus(v, theme);
        display::tick();
        delay(30);
      }
      ui::showStatus(nullptr, theme);
      break;
    }
#endif
    default: break;
  }

  // Keep the Pick Vehicle cursor seed current EVERY loop (not just when the
  // menu is opened) — encoder_input.cpp's OpenVehiclePick handler runs on
  // core 0 the instant the user short-presses "Pick Vehicle", so the seed
  // must already be fresh by then. Auto mode -> row 0 (Auto-detect); locked
  // mode -> the locked profile's row (registry index + 1, since row 0 is the
  // synthetic Auto-detect entry); unknown/stale key falls back to row 0.
  {
    int lockIdx = profileIndexForKey(settings.vehicleKey);
    buttonInput::setVehiclePickSeed(settings.vehicleAuto ? 0
                                    : (uint8_t)(lockIdx < 0 ? 0 : lockIdx + 1));
  }

  // tankKey/tankEff are computed above, outside this guard (see there).
  buttonInput::setTankPickSeed(tankEff);   // picker opens on the current answer

  // Fuel-tank capacity commit from the picker (core 0 queues, core 1 persists).
  // No reboot: DIESEL FILL is recomputed from this every poll, so the new value
  // shows up on the next tick.
  float tankGal;
  if (buttonInput::consumeTankCommit(tankGal)) {
    setTankOverride(settings, tankGal, tankKey);
    saveSettings(settings);
    if (tankGal > 0.0f) Serial.printf("[TANK] capacity set to %.1f gal for %s\n",
                                      tankGal, tankKey[0] ? tankKey : "(default)");
    else                Serial.printf("[TANK] override cleared for %s\n",
                                      tankKey[0] ? tankKey : "(default)");
  }

  // Vehicle-profile pick: core 0 (encoder_input.cpp) only queues the chosen
  // picker index — it has no access to this file's `settings` global. The
  // actual persist + reboot happen here, same as the settings-touching cases
  // in the switch above. Index 0 = Auto-detect row; index i>0 = registry
  // profile i-1 (the picker's row 0 is synthetic, not in PROFILE_REGISTRY).
  uint8_t vehSel;
  if (buttonInput::consumeVehicleCommit(vehSel)) {
    if (vehSel == 0) {                                    // Auto-detect
      settings.vehicleAuto = true;
      settings.vehicleKey[0] = '\0';                       // clear lock; re-detect on next connect
      Serial.println("[VEHICLE] auto-detect enabled — restarting");
    } else {                                              // lock a specific profile
      const char* key = profileKeyAt(vehSel - 1);
      settings.vehicleAuto = false;
      strncpy(settings.vehicleKey, key, sizeof settings.vehicleKey - 1);
      settings.vehicleKey[sizeof settings.vehicleKey - 1] = '\0';
      Serial.printf("[VEHICLE] locked to %s (%s) — restarting\n", key, profileLabelAt(vehSel - 1));
    }
    saveSettings(settings);
    confirmRunningImage();
    delay(100);
    ESP.restart();
  }
#endif

  display::tick();                         // LVGL service + flush + cache touch (core 1)

  // NavState is shared with the core-0 button task. Take a consistent snapshot
  // under the lock; render from the snapshot. (Navigation is buttons-only.)
  NavState snap;
  buttonInput::lockNav();
  snap = navState;
  buttonInput::unlockNav();

  // Once after start-up: offer to update an old camera list. Goes away by itself
  // after 20 s or as soon as the truck moves; never starts anything unasked.
  {
    static uint32_t askedMs = 0;
    static bool askDone = false;
    if (!askDone && now > 9000) {
      if (snap.view == View::Quad && gpsApp::askUpdateNow()) {
        askedMs = now;
        buttonInput::lockNav();
        if (navState.view == View::Quad) navState.view = View::AskUpdate;
        buttonInput::unlockNav();
      }
      askDone = now > 60000 || askedMs;           // the clock may take a moment to be known
    }
    if (snap.view == View::AskUpdate && askedMs && (now - askedMs > 20000 || gpsApp::driving())) {
      buttonInput::lockNav();
      if (navState.view == View::AskUpdate) navState.view = View::Quad;
      buttonInput::unlockNav();
    }
  }

  gpsApp::tick(now, settings, snap, theme == Theme::Night);   // before the theme: it may update the location

  // Resolve the active night theme each tick (tri-state: Auto follows the RTC
  // solar calc; Day/Night are pins; Auto with an unset RTC holds steady). This
  // is the ONLY place the theme changes — manual cycles above just set the mode.
  {
    bool curNight  = (theme == Theme::Night);
    bool wantNight = resolveNight(settings, snap.rtcValid, snap.rtcNow, curNight);
    if (wantNight != curNight) {
      theme = wantNight ? Theme::Night : Theme::Day;
      settings.night = wantNight;                       // persisted -> boot theme
      settings.brightnessPct = wantNight ? 25 : 100;    // convenience preset; Brightness overrides
      display::setBacklight(settings.brightnessPct);
      saveSettings(settings);                           // Auto writes at most ~2x/day
      Serial.printf("[THEME] %s (resolved, mode=%s)\n",
                    wantNight ? "night" : "day", nightModeLabel(settings));
    }
  }

  // Heavy work (sampling + full re-render with SPI flush) throttled to ~12 Hz;
  // also render immediately on a nav change so input response feels instant.
  static uint32_t lastRender = 0;
  static View     lastView   = snap.view;
  static int      lastPage   = snap.quadPage;
  static StatId   lastFocus  = snap.focus;
  static uint8_t  lastMenuSel = snap.menu.sel;
  static uint8_t  lastEditField = snap.editField;
  static uint8_t  lastVehSel = snap.vehSel;
  bool navChanged = snap.view != lastView || snap.quadPage != lastPage ||
                    snap.focus != lastFocus || snap.menu.sel != lastMenuSel ||
                    snap.editField != lastEditField || snap.vehSel != lastVehSel;
  static const uint32_t SPLASH_MS = 6000;   // boot splash duration, then hand off to connect/gauges
  if (now < SPLASH_MS) {
    ui::showSplash(snap.rtcNow, snap.rtcValid);
  } else if (now - lastRender >= 80 || navChanged) {
    ui::hideSplash();
    buttonInput::setCard(false);
    lastRender = now;
    lastView = snap.view; lastPage = snap.quadPage; lastFocus = snap.focus;
    lastMenuSel = snap.menu.sel;
    lastEditField = snap.editField;
    lastVehSel = snap.vehSel;
    // poll() runs on core-0 obdTaskCore0 — only applyReadings + render here.
    // latest() is safe from core 1: it returns a by-value snapshot taken under
    // the source's spinlock (no shared static — see ObdSource::latest()).
    // ONE snapshot per frame: applyReadings and the link-state branch below must
    // agree — two latest() calls could straddle a link transition (one frame of
    // gauges rendered from the blank link-down path), and each call is a spinlock
    // hold + ~380 B copy against the core-0 poll task.
    ObdReadings readings = g_obd.latest();
    applyReadings(gauges, readings, now);
    historyTick(history, gauges, now);    // record 5-min trend (internally 1 Hz)

    // VIN auto-detect: map the connected vehicle's WMI to a registry profile and
    // switch to it automatically (save + reboot), unless locked by a manual Pick
    // Vehicle (settings.vehicleAuto == false). One-shot by construction: after the
    // restart, the saved key resolves on boot and the same VIN maps to the same
    // key, so vinAutoTarget() returns nullptr on the next check — no reboot loop.
    // Reuses `readings` (the one ObdReadings snapshot this frame already took)
    // rather than calling g_obd.latest() again.
    // Never reboot out from under an open overlay. VehiclePick is the case that
    // matters: the user is mid-decision about which profile to lock, and
    // vehicleAuto is still true until they commit, so an arriving VIN could save
    // + restart while their cursor is on the list. Menu/TimeSet are included for
    // the same reason (a restart mid-edit discards the edit). Deferring is free —
    // the VIN persists in `readings`, so this fires on a later frame once they
    // are back on the gauges.
    const bool overlayOpen = snap.view == View::VehiclePick ||
                             snap.view == View::Menu ||
                             snap.view == View::TimeSet;
    // Remember what the vehicle IS, separately from which profile it gets. For a
    // truck we can name but have no profile for, this is the only thing that
    // makes the boot splash say "Ford F-250" instead of the Generic caption --
    // the identity has to be on flash before the OBD link exists at boot.
    // Deliberately NOT gated on vehicleAuto: that flag governs profile
    // SWITCHING, and a user who manually locked a profile still benefits from
    // the dash naming the truck correctly. Writes only on change, so this is
    // one NVS write per vehicle swap, not one per frame.
    if (readings.vin[0] && !overlayOpen) {
      VinIdentity det{};
      const bool named = vinDisplayIdentity(readings.vin, &det);
      const char* dn = named ? det.name   : "";
      const char* de = named ? det.engine : "";
      if (strcmp(settings.detectedName, dn) != 0) {
        strncpy(settings.detectedName, dn, sizeof settings.detectedName - 1);
        settings.detectedName[sizeof settings.detectedName - 1] = '\0';
        strncpy(settings.detectedEngine, de, sizeof settings.detectedEngine - 1);
        settings.detectedEngine[sizeof settings.detectedEngine - 1] = '\0';
        saveSettings(settings);
        Serial.printf("[VIN] identified %s %s\n", dn[0] ? dn : "(none)", de);
      }
    }

    if (settings.vehicleAuto && readings.vin[0] && !overlayOpen) {
      const char* target = vinAutoTarget(readings.vin, settings.vehicleAuto, settings.vehicleKey);
      if (target) {
        strncpy(settings.vehicleKey, target, sizeof settings.vehicleKey - 1);
        settings.vehicleKey[sizeof settings.vehicleKey - 1] = '\0';
        saveSettings(settings);
        Serial.printf("[VIN] auto-detected %s — restarting\n", target);
        confirmRunningImage();
        delay(100);
        ESP.restart();
      }
    }

#if HAS_KNOB_MENU
    // Settings / time-set / picker overlays (top layer; independent of link
    // state). Hide-every-other-one-then-show, rather than each branch naming
    // the overlays it must hide: that pattern needs N-1 correct calls in every
    // one of N branches, and adding a fourth overlay made it four chances per
    // branch to leave a stale full-screen label covering the gauges.
    if (buttonInput::touchMode()) {
      char date[12];
      gpsApp::cameraDate(date, sizeof date);
      ui::showTouch(snap, settings, theme, date);
    } else {
      if (snap.view != View::Menu)        ui::hideMenu();
      if (snap.view != View::TimeSet)     ui::hideTimeSet();
      if (snap.view != View::VehiclePick) ui::hideVehiclePick();
      if (snap.view != View::TankPick)    ui::hideTankPick();

      if      (snap.view == View::Menu)    ui::showMenu(snap.menu, settings, theme, snap.rtcNow);
      else if (snap.view == View::TimeSet) ui::showTimeSet(snap.editDt, snap.editField, theme);
      else if (snap.view == View::VehiclePick)
        ui::showVehiclePick(snap.vehSel, settings.vehicleAuto, theme);
      else if (snap.view == View::TankPick) ui::showTankPick(snap.tank, theme);
    }
#endif

    // Choose screen by OBD link state.
    // Mock build: always show gauges (MockObdSource linkUp is always true, but
    //   the #if keeps the logic simple and avoids the real-only pairing() call).
    // Real build: show gauges once linked; status screen while connecting/pairing.
#if MOCK_OBD
    ui::suppressAlarms(false);
    ui::showStatus(nullptr);
    ui::render(gauges, snap, theme, history, settings.metric);
#else
    bool linked = readings.linkUp;   // same snapshot applyReadings consumed
    if (g_forgetMsgUntil && (int32_t)(g_forgetMsgUntil - now) > 0) {
      // Unconditional, and deliberately ahead of the link-up branch. This used
      // to be an `else if` reached only while disconnected -- but forget() is
      // handled by core 0 on its NEXT poll, so at confirm time the link is still
      // up and the gauges render instead; by the time it drops, the dash has
      // already re-bonded. The acknowledgement was therefore almost never shown,
      // and the button appeared to do nothing.
      ui::showStatus("Adapter forgotten.\nScanning for a new one...", theme);
    } else if (linked) {
      // Startup grace: suppress alarms for 10s after the link FIRST comes up, so
      // the key-on/crank voltage dip can't trip a warning. First link-up only;
      // later reconnects rely on the normal 4s hold-off.
      static bool     linkSeen    = false;
      static uint32_t linkUpSince = 0;
      if (!linkSeen) { linkSeen = true; linkUpSince = now; }
      ui::suppressAlarms(now - linkUpSince < 10000);
      ui::render(gauges, snap, theme, history, settings.metric);
      if (snap.view == View::AskUpdate && !ui::alarmShown()) showAskUpdate();   // an alarm replaces the card
      else ui::showStatus(nullptr);
    } else if (snap.view == View::AskUpdate) {
      ui::suppressAlarms(true);                             // link down: a press answers the question
      ui::render(gauges, snap, theme, history, settings.metric);
      showAskUpdate();
    } else if (snap.view == View::GpsStatus || snap.view == View::Cameras) {
      // These pages do not need the OBD link. Alarms stay off: with the link down
      // the values are old, and one that was up when it dropped must not return.
      ui::suppressAlarms(true);
      ui::hideStatusUnlinked();
      ui::render(gauges, snap, theme, history, settings.metric);
    } else {
#if defined(BLE_OBD)
      char status[256];
      if (buttonInput::touchMode())
        formatConnStatus(g_obd.connStatus(), now, status, sizeof status, "press and hold for settings");
      else
        formatConnStatus(g_obd.connStatus(), now, status, sizeof status);
      { extern volatile char g_bleStep[48]; extern char g_bleScan[240];  // BRING-UP: step + devices seen
        size_t l = strlen(status);
        snprintf(status + l, sizeof status - l, "\n[%s]\n%s", (const char*)g_bleStep, g_bleScan); }
      ui::showStatus(status, theme);
#else
      ui::showStatus(g_obd.pairing() ? "Scanning... see console"
                                     : "Connecting to OBD...", theme);
#endif
    }
#endif
  }
  delay(5);
}
