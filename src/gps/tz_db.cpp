// tz_db.cpp — see tz_db.h. File layout documented in tools/pack_tz.py.
#include "tz_db.h"

#include <cmath>
#include <cstring>

namespace {

constexpr size_t kHeader = 28, kZone = 13, kRing = 28, kVert = 8;
inline uint32_t rdU32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline int32_t rdI32(const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; }

}  // namespace

bool TzDb::open(const uint8_t* data, size_t len) {
  data_ = nullptr;
  if (!data || len < kHeader || std::memcmp(data, "TZ01", 4) != 0) return false;
  const uint32_t zc = rdU32(data + 4), rc = rdU32(data + 8), vc = rdU32(data + 12);
  const uint32_t zo = rdU32(data + 16), ro = rdU32(data + 20), vo = rdU32(data + 24);
  if (zc == 0 || zc > kMaxZones || zo != kHeader) return false;
  if (uint64_t(zo) + uint64_t(zc) * kZone != ro) return false;
  if (uint64_t(ro) + uint64_t(rc) * kRing != vo) return false;
  if (uint64_t(vo) + uint64_t(vc) * kVert != len) return false;
  for (uint32_t i = 0; i < zc; ++i) {
    const uint8_t* z = data + zo + i * kZone;
    int16_t off;
    std::memcpy(&off, z, 2);
    zones_[i].stdOffsetMin = off;
    zones_[i].dstRule = z[2];
    std::memcpy(zones_[i].stdAbbr, z + 3, 5);
    zones_[i].stdAbbr[5] = '\0';
    std::memcpy(zones_[i].dstAbbr, z + 8, 5);
    zones_[i].dstAbbr[5] = '\0';
  }
  // Every ring must point at vertices inside the file and at a real zone.
  for (uint32_t i = 0; i < rc; ++i) {
    const uint8_t* r = data + ro + i * kRing;
    if (r[0] >= zc || uint64_t(rdU32(r + 20)) + rdU32(r + 24) > vc) return false;
  }
  data_ = data;
  zoneCount_ = zc;
  ringCount_ = rc;
  vertCount_ = vc;
  ringOff_ = ro;
  vertOff_ = vo;
  return true;
}

int TzDb::find(double lat, double lon) const {
  if (!data_) return -1;
  const int32_t y = static_cast<int32_t>(std::lround(lat * 1e6));
  const int32_t x = static_cast<int32_t>(std::lround(lon * 1e6));
  bool inside[kMaxZones] = {};
  for (uint32_t i = 0; i < ringCount_; ++i) {
    const uint8_t* r = data_ + ringOff_ + i * kRing;
    if (y < rdI32(r + 4) || y > rdI32(r + 8) || x < rdI32(r + 12) || x > rdI32(r + 16)) continue;
    const uint32_t first = rdU32(r + 20), n = rdU32(r + 24);
    const uint8_t* v = data_ + vertOff_ + size_t(first) * kVert;
    // Ray casting (even-odd): count edges crossing the horizontal ray east of the point.
    bool odd = false;
    for (uint32_t a = 0, b = n - 1; a < n; b = a++) {
      const int64_t ay = rdI32(v + a * kVert), ax = rdI32(v + a * kVert + 4);
      const int64_t by = rdI32(v + b * kVert), bx = rdI32(v + b * kVert + 4);
      if ((ay > y) != (by > y) && x < ax + (bx - ax) * (y - ay) / double(by - ay)) odd = !odd;
    }
    if (odd) inside[r[0]] = !inside[r[0]];
  }
  for (uint32_t z = 0; z < zoneCount_; ++z)
    if (inside[z]) return static_cast<int>(z);
  return -1;
}

bool TzDb::dstAt(double lat, double lon, int stdOffsetMin, bool fallback) const {
  const int z = find(lat, lon);
  return z >= 0 && zones_[z].stdOffsetMin == stdOffsetMin ? zones_[z].dstRule != 0 : fallback;
}
