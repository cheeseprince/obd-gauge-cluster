#pragma once
#include <cstdint>

// alarm_beeper.h - decides when the buzzer sounds for an alarm, and at what pitch. Pure
// logic: no Arduino and no pins, so test/test_alarm_beeper.cpp can run it. buzzer.cpp
// drives the hardware.
//
// Use: call update() every few milliseconds (buzzer.cpp: 10) with what is ON THE SCREEN,
// and play the frequency it returns.
//   Warning:  the short pattern once, when the alarm screen appears.
//   Critical: the long pattern, repeated every PERIOD for as long as the screen is up.
//   None:     silent at once. Dismissing, recovery, a lost link and the start-up grace
//             all take the alarm screen down, so they all end up here.
//
// The buzzer has no volume control (buzzer.cpp), so the sounds differ in pitch and rhythm.
// Which is loudest depends on the buzzer's resonance, which is not documented: choose by ear.
//
// Limits: it follows the alarm screen exactly, so it has the same 4 s hold-off, and an alarm
// that does not show (dismissed, until everything clears) makes no sound.
// All times are milliseconds; the subtractions are safe when millis() wraps.
enum class BeepLevel : uint8_t { None, Warning, Critical };

// The Alarm sound setting. Saved to flash by number: add new ones before COUNT only.
enum class AlarmSound : uint8_t { Off, LowBeep, HighBeep, TwoTone, Siren, Rapid, COUNT };

inline AlarmSound nextAlarmSound(AlarmSound s) {
  return (AlarmSound)(((uint8_t)s + 1) % (uint8_t)AlarmSound::COUNT);
}
inline const char* alarmSoundName(AlarmSound s) {
  static const char* const kNames[] = {"OFF", "low beep", "high beep", "two-tone", "siren", "rapid"};
  static_assert(sizeof kNames / sizeof kNames[0] == (unsigned)AlarmSound::COUNT, "one name per sound");
  return s < AlarmSound::COUNT ? kNames[(uint8_t)s] : "";
}

// Frequency in Hz at `t` ms into a sound's pattern; 0 = silent, and always 0 after its end.
inline uint16_t alarmTone(AlarmSound s, bool critical, uint32_t t) {
  // `count` pulses of `on` ms with `gap` ms between.
  auto pulses = [t](uint32_t count, uint32_t on, uint32_t gap) {
    return t / (on + gap) < count && t % (on + gap) < on;
  };
  switch (s) {
    case AlarmSound::LowBeep:
    case AlarmSound::HighBeep: {
      const bool on = critical ? pulses(3, 100, 80) : pulses(2, 150, 150);
      return !on ? 0 : s == AlarmSound::LowBeep ? 2700 : 4000;
    }
    case AlarmSound::TwoTone:                              // no gaps; 480 or 1440 ms
      return t >= (critical ? 1440u : 480u) ? 0 : t / 120 % 2 ? 2700 : 4000;
    case AlarmSound::Siren:                                // 2000 -> 4500 Hz in 400 ms, again and again
      return t >= (critical ? 1600u : 800u) ? 0 : (uint16_t)(2000 + t % 400 * 2500 / 400);
    case AlarmSound::Rapid:
      return pulses(critical ? 15 : 5, 50, 50) ? 4000 : 0;
    default:
      return 0;
  }
}

class AlarmBeeper {
 public:
  static constexpr uint32_t PERIOD = 3000;            // start of one critical pattern to the next
  static constexpr uint32_t PATTERN_MAX = 1600;       // no pattern is longer
  static constexpr uint32_t PREVIEW_CRIT = 1500;      // preview: the warning, then the critical from here

  // Returns the frequency to play now, 0 for silence.
  uint16_t update(uint32_t now, BeepLevel level, AlarmSound sound) {
    // Only None -> Warning sounds. Critical -> Warning is an improvement: stay quiet.
    if (level == BeepLevel::Warning && last_ == BeepLevel::None) { warn_ = true; warnStart_ = now; }
    if (level != BeepLevel::Warning) warn_ = false;
    if (level != BeepLevel::None) preview_ = false;   // a real alarm wins
    last_ = level;

    if (level == BeepLevel::Critical && (!critSeen_ || now - critStart_ >= PERIOD)) {
      // critStart_ is kept when the level drops, so a value hovering on the limit
      // cannot restart the pattern more often than once per period.
      critSeen_ = true;
      critStart_ = now;
    }
    if (sound == AlarmSound::Off) { warn_ = preview_ = false; return 0; }

    if (level == BeepLevel::Critical) return alarmTone(sound, true, now - critStart_);
    if (warn_ && now - warnStart_ >= PATTERN_MAX) warn_ = false;
    if (warn_) return alarmTone(sound, false, now - warnStart_);
    if (preview_) {
      const uint32_t t = now - previewStart_;
      if (t >= PREVIEW_CRIT + PATTERN_MAX) preview_ = false;
      else return t < PREVIEW_CRIT ? alarmTone(sound, false, t) : alarmTone(sound, true, t - PREVIEW_CRIT);
    }
    return 0;
  }

  // Both patterns once, with no alarm: played when a sound is picked in the settings.
  void preview(uint32_t now) { preview_ = true; previewStart_ = now; }

 private:
  BeepLevel last_ = BeepLevel::None;
  bool      warn_ = false, critSeen_ = false, preview_ = false;
  uint32_t  warnStart_ = 0, critStart_ = 0, previewStart_ = 0;
};
