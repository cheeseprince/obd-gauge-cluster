// buzzer.cpp - drives the CrowPanel Advance 3.5" buzzer (B1, "BEEP_5025") with a tone.
//
// Hardware, from Elecrow's V1.3 and V1.4 schematics: IO8 -> 1K (R21) -> transistor Q4 ->
// buzzer, high = on. Nothing else in this firmware uses IO8. Older board versions are
// not checked.
//
// The schematic does not say whether the buzzer makes its own tone. A 5025 part usually
// does not, so it gets a square wave; heard working on one board at 2700 Hz.
//
// No volume control: the transistor is either on or off, and a 50 % square wave is already
// the loudest drive. How loud it is depends on how near the pitch is to the buzzer's resonance.
#include "buzzer.h"
#include <Arduino.h>
#include <atomic>
#include <esp_timer.h>

static const uint8_t  PIN_BUZZER  = 8;
static const uint32_t START_HZ    = 2700;  // only until the first tone
static const uint8_t  RES_BITS    = 10;
// The LEDC channel is named on purpose. ledcAttach() would hand out channel 1, which shares
// a hardware timer with channel 0, the backlight, and would change the backlight's PWM
// frequency and resolution. Channel 2 is the first one on another timer (timer = channel / 2).
static const uint8_t  LEDC_CHANNEL = 2;

// How often the timer looks at the pattern. Far below the shortest gap (80 ms).
static const uint64_t TICK_US = 10000;

// Written by the main loop, read by the timer task, hence atomic. The beeper itself belongs
// to the timer task alone.
static std::atomic<BeepLevel> g_level{BeepLevel::None};
static std::atomic<AlarmSound> g_sound{AlarmSound::Off};
static std::atomic<bool>      g_preview{false};
static AlarmBeeper g_beeper;
static uint16_t    g_hz = 0;             // what is playing, 0 = silent

// Runs in the esp_timer task, not in an interrupt. A flash write can still hold it up for
// one erase or write at a time, but not for a whole settings save.
static void tick(void*) {
  const uint32_t now = millis();
  if (g_preview.exchange(false)) g_beeper.preview(now);
  const uint16_t hz = g_beeper.update(now, g_level, g_sound);
  if (hz == g_hz) return;
  g_hz = hz;
  ledcWriteTone(PIN_BUZZER, hz);   // 50 % square wave on this channel's own timer; 0 = off
}

namespace buzzer {

void begin() {
  if (!ledcAttachChannel(PIN_BUZZER, START_HZ, RES_BITS, LEDC_CHANNEL)) {
    Serial.println("[BUZZER] PWM setup failed: no alarm sound");
    return;
  }
  ledcWrite(PIN_BUZZER, 0);   // 0 = pin low = transistor off
  esp_timer_create_args_t args = {};
  args.callback = tick;
  args.name = "buzzer";
  args.skip_unhandled_events = true;   // after a hold-up, one call is enough
  esp_timer_handle_t timer = nullptr;
  if (esp_timer_create(&args, &timer) != ESP_OK || esp_timer_start_periodic(timer, TICK_US) != ESP_OK)
    Serial.println("[BUZZER] timer setup failed: no alarm sound");
}

void setAlarm(BeepLevel level, AlarmSound sound) { g_level = level; g_sound = sound; }

// Sets the sound first: the main loop's next setAlarm() may be a whole settings save away, and the
// beeper would play the old sound, or drop the preview if that was OFF.
void preview(AlarmSound sound) { g_sound = sound; g_preview = true; }

}  // namespace buzzer
