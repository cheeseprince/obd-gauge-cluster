// nmea.cpp — see nmea.h.
#include "nmea.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "localtime.h"

namespace {

constexpr int kMaxFields = 24;  // GSV with 4 satellites has 21 fields

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// "ddmm.mmmm" / "dddmm.mmmm" plus hemisphere -> signed decimal degrees.
// Returns false for an empty field.
bool parseCoord(const char* v, const char* hemi, double& out) {
  if (!v[0] || !hemi[0]) return false;
  const double raw = std::atof(v);
  const int degrees = static_cast<int>(raw / 100);
  out = degrees + (raw - degrees * 100) / 60.0;
  if (hemi[0] == 'S' || hemi[0] == 'W') out = -out;
  return true;
}

}  // namespace

void nmeaCommand(const char* body, char* out, size_t len) {
  unsigned char cs = 0;
  for (const char* p = body; *p; ++p) cs ^= static_cast<unsigned char>(*p);
  std::snprintf(out, len, "$%s*%02X\r\n", body, cs);
}

GpsFix NmeaParser::currentFix(uint32_t nowMs) const {
  GpsFix f = fix_;
  if (f.valid && nowMs - lastRmcMs_ > kStaleMs) f.valid = false;  // unsigned: wrap-safe
  return f;
}

bool NmeaParser::feed(char c, uint32_t nowMs) {
  nowMs_ = nowMs;
  if (c == '$') {  // start of a sentence: always restart
    inSentence_ = true;
    len_ = 0;
    return false;
  }
  if (!inSentence_) return false;
  if (c == '\r' || c == '\n') {
    inSentence_ = false;
    line_[len_] = '\0';
    return processLine();
  }
  if (len_ >= kMaxLine) {  // overlong: drop the whole sentence
    inSentence_ = false;
    return false;
  }
  line_[len_++] = c;
  return false;
}

bool NmeaParser::processLine() {
  // Verify the "*hh" checksum: XOR of every byte between '$' and '*'.
  char* star = std::strchr(line_, '*');
  const int hi = star && std::strlen(star) >= 3 ? hexVal(star[1]) : -1;
  const int lo = star && std::strlen(star) >= 3 ? hexVal(star[2]) : -1;
  unsigned char cs = 0;
  for (char* p = line_; star && p < star; ++p) cs ^= static_cast<unsigned char>(*p);
  if (hi < 0 || lo < 0 || cs != ((hi << 4) | lo)) {
    ++status_.checksumErrors;
    return false;
  }
  *star = '\0';
  ++status_.sentences;

  // Split on commas (empty fields preserved as "").
  const char* f[kMaxFields];
  int n = 0;
  char* p = line_;
  f[n++] = p;
  while (*p && n < kMaxFields) {
    if (*p == ',') { *p = '\0'; f[n++] = p + 1; }
    ++p;
  }
  if (std::strlen(f[0]) < 5) return false;
  const char* type = f[0] + 2;  // skip the talker id
  // Sentences this firmware turns off at the receiver; seeing them means it
  // forgot the configuration (power cycle / reset) and needs it again.
  if (!std::strcmp(type, "GLL") || !std::strcmp(type, "VTG") || !std::strcmp(type, "ZDA")) {
    ++status_.unwanted;
    return false;
  }
  if (!std::strcmp(type, "TXT") && n >= 5) {  // 4 = text
    if (!std::strcmp(f[4], "ANTENNA OK")) status_.antenna = AntennaState::Ok;
    else if (!std::strcmp(f[4], "ANTENNA OPEN")) status_.antenna = AntennaState::Open;
    else if (!std::strcmp(f[4], "ANTENNA SHORT")) status_.antenna = AntennaState::Short;
    return false;
  }

  if (std::strcmp(type, "RMC") == 0 && n >= 10) {
    ++status_.rmcCount;
    // 1 time hhmmss.sss, 2 status, 3 lat, 4 N/S, 5 lon, 6 E/W, 7 speed kn, 8 course, 9 date ddmmyy
    // Time comes from the GPS's own clock and is usable before a position fix.
    fix_.timeValid = std::strlen(f[1]) >= 6 && std::strlen(f[9]) == 6;
    if (fix_.timeValid) {
      auto two = [](const char* s) { return (s[0] - '0') * 10 + (s[1] - '0'); };
      CivilTime c{};
      c.hour = two(f[1]); c.minute = two(f[1] + 2); c.second = two(f[1] + 4);
      c.day = two(f[9]); c.month = two(f[9] + 2); c.year = 2000 + two(f[9] + 4);
      fix_.utcUnix = toUnix(c);
    }
    double lat = 0, lon = 0;
    const bool pos = parseCoord(f[3], f[4], lat) && parseCoord(f[5], f[6], lon);
    fix_.valid = (f[2][0] == 'A') && pos;
    if (fix_.valid) {
      lastRmcMs_ = nowMs_;
      everValid_ = true;
      fix_.lat = lat;
      fix_.lon = lon;
      fix_.speedMph = std::atof(f[7]) * 1.15078;
      fix_.courseValid = f[8][0] != '\0';
      if (fix_.courseValid) fix_.courseDeg = std::atof(f[8]);
    }
    return true;
  }
  if (std::strcmp(type, "GGA") == 0 && n >= 10) {
    fix_.satsUsed = std::atoi(f[7]);  // 7 = satellites used
    status_.altValid = f[9][0] != '\0';  // 9 = altitude, metres above mean sea level
    if (status_.altValid) status_.altitudeM = std::atof(f[9]);
    return true;
  }
  if (std::strcmp(type, "GSA") == 0 && n >= 17) {
    // 2 fix type (1 none, 2 2D, 3 3D), 3..14 PRNs used, 15 PDOP, 16 HDOP, 17 VDOP
    status_.fixType = std::atoi(f[2]);
    status_.hdop = std::atof(f[16]);
    return false;  // detail only: no change to the fix
  }
  if (std::strcmp(type, "GSV") == 0 && n >= 4) {
    // 1 total messages, 2 message number, 3 sats in view, then {prn, elev, az, snr} x <= 4
    ConstellationView* v = nullptr;
    const char t0 = f[0][0], t1 = f[0][1];
    if (t0 == 'G' && t1 == 'P') v = &status_.gps;
    else if (t0 == 'G' && t1 == 'L') v = &status_.glonass;
    else if (t0 == 'G' && t1 == 'A') v = &status_.galileo;
    else if ((t0 == 'B' && t1 == 'D') || (t0 == 'G' && t1 == 'B')) v = &status_.beidou;
    if (!v) return false;
    if (std::atoi(f[2]) == 1) v->count = 0;  // message 1 starts a fresh list
    v->inView = static_cast<uint8_t>(std::atoi(f[3]));
    for (int i = 4; i + 3 < n && v->count < ConstellationView::kMax; i += 4) {
      if (!f[i][0]) continue;
      v->sats[v->count].prn = static_cast<uint8_t>(std::atoi(f[i]));
      v->sats[v->count].snr = static_cast<uint8_t>(std::atoi(f[i + 3]));
      ++v->count;
    }
    return false;
  }
  return false;
}
