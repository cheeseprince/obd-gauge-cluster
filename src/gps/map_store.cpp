// map_store.cpp — see map_store.h.
#include "map_store.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

uint8_t MapReader::u8() {
  if (p_ >= end_) { ok_ = false; return 0; }
  return *p_++;
}
uint32_t MapReader::varint() {
  uint32_t v = 0;
  for (int shift = 0; shift < 35; shift += 7) {
    const uint8_t b = u8();
    if (!ok_) return 0;
    v |= (uint32_t)(b & 0x7F) << shift;
    if (!(b & 0x80)) return v;
  }
  ok_ = false;
  return 0;
}
int32_t MapReader::zigzag() {
  const uint32_t v = varint();
  return (int32_t)(v >> 1) ^ -(int32_t)(v & 1);
}
const char* MapReader::bytes(size_t n) {
  if ((size_t)(end_ - p_) < n) { ok_ = false; return nullptr; }
  const char* r = reinterpret_cast<const char*>(p_);
  p_ += n;
  return r;
}

namespace {
constexpr int kN[3] = {50, 25, 100};  // cells per degree at each level
constexpr uint32_t kBase[3] = {0, 50 * 50, 50 * 50 + 25 * 25};
constexpr uint32_t kIdx = kBase[2] + 100 * 100 + 1;
void fileName(int lat, int lon, char* out, size_t n) {
  std::snprintf(out, n, "%c%02d%c%03d.FKM", lat < 0 ? 'S' : 'N', lat < 0 ? -lat : lat, lon < 0 ? 'W' : 'E',
                lon < 0 ? -lon : lon);
}
}  // namespace

MapStore::File* MapStore::file(int lat, int lon) {
  File* victim = &files_[0];
  for (File& f : files_) {
    if (f.used && f.lat == lat && f.lon == lon) { f.tick = ++tick_; return f.ok ? &f : nullptr; }
    if (!f.used || f.tick < victim->tick) victim = &f;
  }
  File& f = *victim;
  if (!f.idx) f.idx = static_cast<uint32_t*>(alloc_(kIdx * sizeof(uint32_t)));
  if (!f.idx) return nullptr;
  f.used = true; f.ok = false; f.lat = lat; f.lon = lon; f.tick = ++tick_;
  char name[16];
  fileName(lat, lon, name, sizeof name);
  uint8_t h[kMapHeader];
  ++reads_;
  if (!io_.read(name, 0, h, sizeof h) || std::memcmp(h, "FKM2", 4) != 0) return nullptr;
  uint16_t n0, n1;
  std::memcpy(&n0, h + 8, 2);
  std::memcpy(&n1, h + 10, 2);
  if (n0 != kN[0] || n1 != kN[1]) return nullptr;
  f.ok = io_.read(name, kMapHeader, f.idx, kIdx * sizeof(uint32_t));
  return f.ok ? &f : nullptr;
}

bool MapStore::tile(int level, double lat, double lon, MapTile& t) {
  const int per = kN[level];
  // Integer cell numbers from the pole/antimeridian, so edges cannot disagree.
  const int32_t gy = (int32_t)std::floor((lat + 90) * per + 1e-9), gx = (int32_t)std::floor((lon + 180) * per + 1e-9);
  const int flat = gy / per - 90, flon = gx / per - 180;
  t.lat0 = (double)gy / per - 90;
  t.lon0 = (double)gx / per - 180;
  t.cell = 1.0 / per;
  Slot* victim = &slots_[0];
  for (Slot& s : slots_) {
    if (s.used && s.level == level && s.gx == gx && s.gy == gy) {
      s.tick = ++tick_;
      t.data = s.buf; t.len = s.len;
      return true;
    }
    if (!s.used) { if (victim->used) victim = &s; }
    else if (victim->used && s.tick < victim->tick) victim = &s;
  }
  const File* f = file(flat, flon);
  if (!f) return false;
  const uint32_t i = kBase[level] + (uint32_t)(gy % per) * per + (uint32_t)(gx % per);
  const uint32_t a = f->idx[i], b = f->idx[i + 1];
  if (b < a || b - a > kMaxTile) return false;
  Slot& s = *victim;
  s.used = false;
  const uint32_t len = b - a;
  if (len > s.cap) {
    // Grow only, rounded up: buffers settle quickly and never fragment the heap.
    const uint32_t cap = (len + 32767) & ~32767u;
    void* p = alloc_(cap);
    if (!p) return false;
    // The old, smaller buffer goes back through free(), which PSRAM blocks accept.
    ::free(s.buf);
    s.buf = static_cast<uint8_t*>(p);
    s.cap = cap;
  }
  if (len) {
    char name[16];
    fileName(flat, flon, name, sizeof name);
    ++reads_;
    if (!io_.read(name, a, s.buf, len)) return false;
  }
  s.used = true; s.level = level; s.gx = gx; s.gy = gy; s.len = len; s.tick = ++tick_;
  t.data = s.buf; t.len = len;
  return true;
}

void MapStore::forget() {
  for (File& f : files_) f.used = false;
  for (Slot& s : slots_) s.used = false;
}

void MapStore::release() {
  forget();
  for (Slot& s : slots_) { ::free(s.buf); s.buf = nullptr; s.cap = 0; }
}
