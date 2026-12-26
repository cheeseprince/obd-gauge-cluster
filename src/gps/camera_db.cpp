// camera_db.cpp — see camera_db.h. File layout documented in tools/gps/pack_cameras.py.
#include "camera_db.h"

#include <cmath>
#include <cstring>

#include "geo.h"

namespace {

constexpr size_t kHeader1 = 32, kHeader2 = 36;  // FLK1, FLK2
constexpr size_t kMultiSize = 12;               // u32 record, u8 dir[8]
constexpr size_t kCellSize = 8;
constexpr size_t kRecord1 = 9;     // i32 latE6, i32 lonE6, u8 brand (packed)
constexpr size_t kRecord2 = 10;    // the same + u8 direction code
constexpr uint8_t kDirMulti = 254;

// memcpy-based reads: the blob has no alignment guarantees.
inline uint32_t rdU32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline int32_t rdI32(const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; }

}  // namespace

bool CameraDb::open(const uint8_t* data, size_t len) {
  data_ = nullptr;
  if (!data || len < kHeader2) return false;
  const bool v2 = std::memcmp(data, "FLK2", 4) == 0;
  if (!v2 && std::memcmp(data, "FLK1", 4) != 0) return false;
  const size_t header = v2 ? kHeader2 : kHeader1, recSize = v2 ? kRecord2 : kRecord1;
  const uint32_t multi = v2 ? rdU32(data + 32) : 0;
  const uint32_t count = rdU32(data + 4), brandCount = rdU32(data + 8);
  const uint32_t cellCount = rdU32(data + 12);
  const int32_t cellDeg = rdI32(data + 16);
  const uint32_t brandOff = rdU32(data + 20), cellOff = rdU32(data + 24), recOff = rdU32(data + 28);
  // Sections must be in order and exactly fill the buffer.
  if (brandCount == 0 || brandCount > kMaxBrands || cellDeg <= 0) return false;
  if (brandOff != header || cellOff < brandOff || recOff < cellOff) return false;
  if (static_cast<uint64_t>(cellOff) + uint64_t(cellCount) * kCellSize != recOff) return false;
  if (static_cast<uint64_t>(recOff) + uint64_t(count) * recSize + uint64_t(multi) * kMultiSize != len) return false;

  // Every NUL-terminated brand string must end inside the brand section.
  size_t pos = brandOff;
  for (uint32_t i = 0; i < brandCount; ++i) {
    const void* nul = std::memchr(data + pos, '\0', cellOff - pos);
    if (!nul) return false;
    pos = static_cast<const uint8_t*>(nul) - data + 1;
  }

  data_ = data;
  len_ = len;
  count_ = count;
  brandCount_ = brandCount;
  brandOff_ = brandOff;
  cellCount_ = cellCount;
  cellDegE6_ = cellDeg;
  cellOff_ = cellOff;
  recOff_ = recOff;
  recSize_ = static_cast<uint32_t>(recSize);
  multiCount_ = multi;
  multiOff_ = recOff + count * static_cast<uint32_t>(recSize);
  return true;
}

const char* CameraDb::brandName(uint8_t idx) const {
  if (!data_ || idx == 0 || idx >= brandCount_) return "Unknown";
  // Walk the list: rarely needed, and open() checked that every string ends.
  const char* s = reinterpret_cast<const char*>(data_ + brandOff_);
  while (idx--) s += std::strlen(s) + 1;
  return s;
}

uint32_t CameraDb::cellIdAt(uint32_t i) const { return rdU32(data_ + cellOff_ + i * kCellSize); }
uint32_t CameraDb::cellFirstAt(uint32_t i) const { return rdU32(data_ + cellOff_ + i * kCellSize + 4); }

long CameraDb::findCell(uint32_t cellId) const {
  uint32_t lo = 0, hi = cellCount_;  // binary search over the sorted cell ids
  while (lo < hi) {
    const uint32_t mid = lo + (hi - lo) / 2;
    const uint32_t v = cellIdAt(mid);
    if (v == cellId) return static_cast<long>(mid);
    if (v < cellId) lo = mid + 1; else hi = mid;
  }
  return -1;
}

size_t CameraDb::query(double lat, double lon, double radiusM, CameraHit* out, size_t maxOut) const {
  if (!data_ || maxOut == 0) return 0;
  // Same cell maths as pack_cameras.cell_id(): integer micro-degrees from (-90, -180).
  const long latCell = (std::lround(lat * 1e6) + 90000000L) / cellDegE6_;
  const long lonCell = (std::lround(lon * 1e6) + 180000000L) / cellDegE6_;

  size_t n = 0;
  for (long dLat = -1; dLat <= 1; ++dLat) {
    for (long dLon = -1; dLon <= 1; ++dLon) {
      const long la = latCell + dLat, lo = lonCell + dLon;
      if (la < 0 || lo < 0 || lo > 0xFFFF) continue;
      const long idx = findCell(static_cast<uint32_t>((la << 16) | lo));
      if (idx < 0) continue;
      const uint32_t first = cellFirstAt(idx);
      const uint32_t end = (uint32_t(idx) + 1 < cellCount_) ? cellFirstAt(idx + 1) : count_;
      for (uint32_t r = first; r < end; ++r) {
        const uint8_t* rec = data_ + recOff_ + size_t(r) * recSize_;
        const double cLat = rdI32(rec) / 1e6, cLon = rdI32(rec + 4) / 1e6;
        const double d = geo::distanceM(lat, lon, cLat, cLon);
        if (d > radiusM) continue;
        // Bounded insertion sort: out[] stays the maxOut nearest, nearest first.
        if (n == maxOut && d >= out[n - 1].distM) continue;
        size_t pos = (n < maxOut) ? n++ : maxOut - 1;
        while (pos > 0 && out[pos - 1].distM > d) { out[pos] = out[pos - 1]; --pos; }
        out[pos] = CameraHit{d, geo::bearingDeg(lat, lon, cLat, cLon), rec[8],
                             recSize_ == kRecord2 ? rec[9] : uint8_t{255}, r};
      }
    }
  }
  return n;
}

int CameraDb::directions(const CameraHit& h, uint8_t out[8]) const {
  if (h.dir < 180) { out[0] = h.dir; return 1; }
  if (h.dir != kDirMulti || !data_) return 0;
  uint32_t lo = 0, hi = multiCount_;  // sorted by record number
  while (lo < hi) {
    const uint32_t mid = lo + (hi - lo) / 2;
    if (rdU32(data_ + multiOff_ + mid * kMultiSize) < h.rec) lo = mid + 1; else hi = mid;
  }
  const uint8_t* m = data_ + multiOff_ + lo * kMultiSize;
  if (lo >= multiCount_ || rdU32(m) != h.rec) return 0;
  int n = 0;
  for (int i = 0; i < 8; ++i) if (m[4 + i] < 180) out[n++] = m[4 + i];
  return n;
}
