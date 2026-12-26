// nmea.h — minimal NMEA 0183 parser for the Air530Z GPS (RMC + GGA only).
// Pure C++ (no Arduino); host-tested in test/gps/test_nmea.cpp.
//
// Feed it one byte at a time from the GPS UART. Sentences without a correct
// "*hh" checksum are discarded, so line noise can never fake a fix. Any talker
// id is accepted (GP = GPS, GN = combined, BD = BeiDou).
#pragma once
#include <stddef.h>
#include <stdint.h>

struct GpsFix {
  bool valid = false;        // RMC status 'A' with a position
  double lat = 0, lon = 0;   // decimal degrees, south/west negative
  double speedMph = 0;       // RMC speed over ground (knots x 1.15078)
  double courseDeg = 0;      // RMC course over ground, degrees true
  bool courseValid = false;  // false when the course field is empty (stopped)
  int satsUsed = 0;          // GGA satellites used in the fix
  bool timeValid = false;    // RMC carried a UTC time and date (can be true without a position)
  int64_t utcUnix = 0;       // that time as Unix seconds
};

// One satellite from a GSV sentence. snr 0 = in view but not being tracked.
struct SatInfo {
  uint8_t prn = 0;
  uint8_t snr = 0;  // C/N0, dB-Hz
};

// Satellites in view for one constellation (from that talker's GSV messages).
struct ConstellationView {
  static constexpr int kMax = 16;
  uint8_t inView = 0;  // what the receiver reports in view
  uint8_t count = 0;   // entries in sats[] (<= kMax)
  SatInfo sats[kMax];
};

// What the receiver says about its antenna ("$GPTXT,...,ANTENNA OK").
enum class AntennaState : uint8_t { Unknown, Ok, Open, Short };

// Receiver detail for the GPS status screen.
struct GpsStatus {
  ConstellationView gps, glonass, galileo, beidou;  // talkers GP, GL, GA, BD/GB
  int fixType = 0;           // GSA: 1 none, 2 2D, 3 3D (0 = not reported yet)
  double hdop = 0;           // GSA horizontal dilution of precision
  double altitudeM = 0;      // GGA altitude above mean sea level
  bool altValid = false;
  uint32_t sentences = 0;       // checksum-valid sentences of any type
  uint32_t checksumErrors = 0;  // sentences dropped for a bad or missing checksum
  uint32_t unwanted = 0;        // GLL/VTG/ZDA seen: output config not (or no longer) applied
  uint32_t rmcCount = 0;        // position sentences, valid or not: one per receiver update
  AntennaState antenna = AntennaState::Unknown;
};

// "$<body>*hh\r\n" with the NMEA XOR checksum, for commands sent TO the
// receiver (e.g. the Air530Z's $PCAS03 output configuration).
void nmeaCommand(const char* body, char* out, size_t len);

class NmeaParser {
 public:
  // Consume one byte. Returns true when a complete, checksum-valid RMC or GGA
  // sentence was processed (fix() may have changed). nowMs (e.g. millis())
  // timestamps a valid RMC for currentFix().
  bool feed(char c, uint32_t nowMs = 0);
  const GpsFix& fix() const { return fix_; }
  const GpsStatus& status() const { return status_; }
  // millis() of the last valid RMC position, and whether there has ever been one.
  uint32_t lastValidMs() const { return lastRmcMs_; }
  bool everValid() const { return everValid_; }

  // The fix as of nowMs: invalid if no valid RMC has arrived for more than
  // kStaleMs, so a GPS that stops producing positions (bad contact, dropped
  // bytes) can never leave arrows frozen at an old position.
  static constexpr uint32_t kStaleMs = 3000;
  GpsFix currentFix(uint32_t nowMs) const;

 private:
  uint32_t lastRmcMs_ = 0;
  bool everValid_ = false;
  uint32_t nowMs_ = 0;
  static constexpr size_t kMaxLine = 96;  // NMEA max is 82; longer = garbage
  bool processLine();
  char line_[kMaxLine + 1] = {};
  size_t len_ = 0;
  bool inSentence_ = false;
  GpsFix fix_;
  GpsStatus status_;
};
