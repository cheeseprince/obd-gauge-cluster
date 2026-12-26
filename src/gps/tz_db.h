// tz_db.h — which US time zone contains a point, from the packed "TZ01" file
// made by tools/pack_tz.py (timezone-boundary-builder 2026f, ODbL).
// Pure C++; host-tested in test/test_tz_db.cpp. On the device the buffer is
// the tz.bin blob linked into flash.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "localtime.h"

class TzDb {
 public:
  bool open(const uint8_t* data, size_t len);
  uint32_t zoneCount() const { return zoneCount_; }
  const TzZone& zone(int i) const { return zones_[i]; }

  // Zone index containing (lat, lon), or -1 if none (offshore, abroad, or a
  // coastline lost to simplification): the caller keeps its last known zone.
  // Even-odd rule over each zone's rings, with a bounding-box pre-check.
  int find(double lat, double lon) const;

  // Is US DST observed at a typed-in location? From its zone, but only if that
  // zone's standard offset agrees with stdOffsetMin; otherwise `fallback`.
  bool dstAt(double lat, double lon, int stdOffsetMin, bool fallback) const;

 private:
  static constexpr int kMaxZones = 16;
  const uint8_t* data_ = nullptr;
  uint32_t zoneCount_ = 0, ringCount_ = 0, vertCount_ = 0;
  uint32_t ringOff_ = 0, vertOff_ = 0;
  TzZone zones_[kMaxZones] = {};
};
