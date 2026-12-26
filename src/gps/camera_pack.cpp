// camera_pack.cpp — see camera_pack.h. File layout: tools/gps/pack_cameras.py.
#include "camera_pack.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {
constexpr uint8_t kNone = 255, kMulti = 254;
constexpr int32_t kCellE6 = 40000;
constexpr uint32_t kHeader = 36;
void le32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
// Half a direction, 0..179. lrint rounds halves to even, as Python's round() does.
uint8_t half(double d) { return (uint8_t)(((lrint(d / 2) % 180) + 180) % 180); }
}  // namespace

CameraPacker::CameraPacker(Alloc alloc) {
  recs_ = static_cast<Rec*>(alloc(sizeof(Rec) * kMaxCameras));
  multi_ = static_cast<uint8_t(*)[8]>(alloc(8 * kMaxMulti));
  names_ = static_cast<char(*)[64]>(alloc(64 * 256));
  if (names_) { std::strcpy(names_[0], "Unknown"); nNames_ = 1; }
}

uint32_t CameraPacker::cell(const Rec& r) {
  return ((uint32_t)((r.lat + 90000000) / kCellE6) << 16) | (uint32_t)((r.lon + 180000000) / kCellE6);
}

// --- JSON events ------------------------------------------------------------

bool CameraPacker::open(bool array) {
  if (done_ || depth_ >= kMaxDepth) return false;
  if (depth_ && lv_[depth_ - 1].array) ++lv_[depth_ - 1].index;
  // features[i] starts: root object, "features" array, this object.
  if (!array && depth_ == 2 && lv_[1].key == kFeatures && lv_[1].array) {
    point_ = hasDir_ = north_ = false;
    nXy_ = nDirs_ = 0;
    brand_[0] = 0;
  }
  lv_[depth_++] = {array, key_, 0};
  key_ = kOther;
  wantKey_ = !array;
  return true;
}

bool CameraPacker::close(bool array) {
  if (!depth_ || lv_[depth_ - 1].array != array) return false;
  --depth_;
  wantKey_ = depth_ && !lv_[depth_ - 1].array;
  if (!depth_) done_ = true;
  if (!array && depth_ == 2 && lv_[1].key == kFeatures && lv_[1].array) return endFeature();
  return true;
}

void CameraPacker::scalar(bool isString) {
  buf_[len_] = 0;
  const Level& in = lv_[depth_ - 1];
  if (depth_ == 4 && lv_[1].key == kFeatures) {               // a member of geometry or properties
    if (in.key == kGeometry && key_ == kType) point_ = isString && !std::strcmp(buf_, "Point");
    if (in.key == kProperties && isString && key_ == kBrand) {
      std::strncpy(brand_, buf_, sizeof brand_ - 1);
      brand_[sizeof brand_ - 1] = 0;
    }
    if (in.key == kProperties && !isString && key_ == kDirection && buf_[0] != 'n') { hasDir_ = true; dir_ = std::strtod(buf_, nullptr); }
    if (in.key == kProperties && isString && key_ == kCardinal) {
      const char* s = buf_;
      while (*s == ' ') ++s;
      size_t n = std::strlen(s);
      while (n && s[n - 1] == ' ') --n;
      north_ = (n == 1 && (s[0] | 32) == 'n');
      if (n == 5) { north_ = true; for (size_t i = 0; i < 5; ++i) north_ = north_ && (s[i] | 32) == "north"[i]; }
    }
  } else if (depth_ == 5 && in.array && !isString && buf_[0] != 'n') {
    if (lv_[3].key == kGeometry && in.key == kCoordinates && nXy_ < 2) xy_[nXy_++] = std::strtod(buf_, nullptr);
    if (lv_[3].key == kProperties && in.key == kDirections) {
      const uint8_t h = half(std::strtod(buf_, nullptr));
      if (nDirs_ < 8 && std::find(dirs_, dirs_ + nDirs_, h) == dirs_ + nDirs_) dirs_[nDirs_++] = h;
    }
  }
  key_ = kOther;
}

bool CameraPacker::endFeature() {
  if (!point_ || nXy_ < 2 || std::fabs(xy_[0]) > 180 || std::fabs(xy_[1]) > 90) return true;  // skip it
  if (n_ >= kMaxCameras) return false;
  Rec r;
  r.lat = (int32_t)lrint(xy_[1] * 1e6);
  r.lon = (int32_t)lrint(xy_[0] * 1e6);
  // A lone 0 is mostly a default, not a measurement: see pack_cameras.py.
  if (!nDirs_ && hasDir_ && (dir_ != 0 || north_)) dirs_[nDirs_++] = half(dir_);
  r.dir = nDirs_ == 0 ? kNone : nDirs_ == 1 ? dirs_[0] : kMulti;
  r.multi = 0;
  if (nDirs_ > 1) {
    if (nMulti_ >= kMaxMulti) return false;
    std::memset(multi_[nMulti_], kNone, 8);
    std::memcpy(multi_[nMulti_], dirs_, nDirs_);
    r.multi = (uint16_t)nMulti_++;
  }
  uint32_t b = 0;
  if (brand_[0]) {
    while (b < nNames_ && std::strcmp(names_[b], brand_)) ++b;
    if (b == nNames_) {
      if (nNames_ >= 256) return false;
      std::strcpy(names_[nNames_++], brand_);
    }
  }
  r.brand = (uint8_t)b;
  recs_[n_++] = r;
  return true;
}

// --- tokenizer --------------------------------------------------------------

bool CameraPacker::feed(const char* d, size_t len) {
  static const struct { const char* s; Key k; } kKeys[] = {
      {"features", kFeatures}, {"geometry", kGeometry}, {"type", kType}, {"coordinates", kCoordinates},
      {"properties", kProperties}, {"brand", kBrand}, {"direction", kDirection}, {"directions", kDirections},
      {"directionCardinal", kCardinal}};
  auto utf8 = [this](uint32_t c) {
    if (c < 0x80) put((char)c);
    else if (c < 0x800) { put((char)(0xC0 | c >> 6)); put((char)(0x80 | (c & 63))); }
    else if (c < 0x10000) { put((char)(0xE0 | c >> 12)); put((char)(0x80 | (c >> 6 & 63))); put((char)(0x80 | (c & 63))); }
    else { put((char)(0xF0 | c >> 18)); put((char)(0x80 | (c >> 12 & 63))); put((char)(0x80 | (c >> 6 & 63))); put((char)(0x80 | (c & 63))); }
  };
  for (size_t i = 0; i < len && !bad_; ++i) {
    const char c = d[i];
    switch (st_) {
      case St::String:
        if (c == '\\') st_ = St::Escape;
        else if (c == '"') {
          st_ = St::Value;
          if (isKey_) {
            buf_[len_] = 0;
            key_ = kOther;
            if (!long_) for (const auto& k : kKeys) if (!std::strcmp(buf_, k.s)) key_ = k.k;
            wantKey_ = false;
          } else if (depth_) scalar(true);
        } else put(c);
        break;
      case St::Escape:
        st_ = St::String;
        switch (c) {
          case 'n': put('\n'); break;
          case 't': put('\t'); break;
          case 'r': put('\r'); break;
          case 'b': put('\b'); break;
          case 'f': put('\f'); break;
          case 'u': st_ = St::Unicode; uni_ = 0; uniN_ = 0; break;
          default: put(c);
        }
        break;
      case St::Unicode: {
        const int v = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (v < 0) { bad_ = true; break; }
        uni_ = uni_ << 4 | (uint32_t)v;
        if (++uniN_ < 4) break;
        st_ = St::String;
        if (uni_ >= 0xD800 && uni_ < 0xDC00) hi_ = uni_;
        else if (uni_ >= 0xDC00 && uni_ < 0xE000) utf8(0x10000 + ((hi_ - 0xD800) << 10) + (uni_ - 0xDC00));
        else utf8(uni_);
        break;
      }
      case St::Bare:                                        // number, true, false, null
        if (c != ',' && c != '}' && c != ']' && c != ' ' && c != '\n' && c != '\r' && c != '\t') { put(c); break; }
        st_ = St::Value;
        scalar(false);
        [[fallthrough]];
      case St::Value:
        switch (c) {
          case ' ': case '\n': case '\r': case '\t': case ':': break;
          case ',': if (!depth_) bad_ = true; else wantKey_ = !lv_[depth_ - 1].array; break;
          case '{': bad_ = !open(false); break;
          case '[': bad_ = !open(true); break;
          case '}': bad_ = !close(false); break;
          case ']': bad_ = !close(true); break;
          case '"': if (!depth_) { bad_ = true; break; }
                    st_ = St::String; len_ = 0; long_ = false; isKey_ = wantKey_; break;
          default:  if (!depth_ || wantKey_) { bad_ = true; break; }
                    st_ = St::Bare; len_ = 0; long_ = false; put(c);
        }
        break;
    }
  }
  return !bad_;
}

// --- output -----------------------------------------------------------------

bool CameraPacker::finish(Sink sink, void* ctx, uint32_t& size) {
  size = 0;
  if (bad_ || !done_ || !n_) return false;

  // Brands: 0 stays "Unknown", the rest in byte order (= Python's order for UTF-8).
  uint8_t order[256], rank[256];
  for (uint32_t i = 0; i < nNames_; ++i) order[i] = (uint8_t)i;
  std::sort(order + 1, order + nNames_, [this](uint8_t a, uint8_t b) { return std::strcmp(names_[a], names_[b]) < 0; });
  uint32_t brandBytes = 0;
  for (uint32_t i = 0; i < nNames_; ++i) { rank[order[i]] = (uint8_t)i; brandBytes += (uint32_t)std::strlen(names_[order[i]]) + 1; }
  for (uint32_t i = 0; i < n_; ++i) recs_[i].brand = rank[recs_[i].brand];

  auto dirs = [this](const Rec& r, uint8_t out[8]) {
    std::memset(out, 0, 8);
    if (r.dir == kNone) return 0;
    if (r.dir != kMulti) { out[0] = r.dir; return 1; }
    int k = 0;
    while (k < 8 && multi_[r.multi][k] != kNone) { out[k] = multi_[r.multi][k]; ++k; }
    return k;
  };
  std::sort(recs_, recs_ + n_, [&](const Rec& a, const Rec& b) {
    const uint32_t ca = cell(a), cb = cell(b);
    if (ca != cb) return ca < cb;
    if (a.lat != b.lat) return a.lat < b.lat;
    if (a.lon != b.lon) return a.lon < b.lon;
    if (a.brand != b.brand) return a.brand < b.brand;
    uint8_t da[8], db[8];
    const int na = dirs(a, da), nb = dirs(b, db);
    const int c = std::memcmp(da, db, (size_t)std::min(na, nb));
    return c ? c < 0 : na < nb;
  });
  uint32_t cells = 0;
  for (uint32_t i = 0; i < n_; ++i) if (!i || cell(recs_[i]) != cell(recs_[i - 1])) ++cells;

  bool ok = true;
  auto out = [&](const void* p, size_t len) { ok = ok && sink(ctx, static_cast<const uint8_t*>(p), len); size += (uint32_t)len; };
  uint8_t h[kHeader];
  std::memcpy(h, "FLK2", 4);
  const uint32_t cellOff = kHeader + brandBytes, recOff = cellOff + cells * 8;
  const uint32_t f[8] = {n_, nNames_, cells, (uint32_t)kCellE6, kHeader, cellOff, recOff, nMulti_};
  for (int i = 0; i < 8; ++i) le32(h + 4 + i * 4, f[i]);
  out(h, sizeof h);
  for (uint32_t i = 0; i < nNames_; ++i) out(names_[order[i]], std::strlen(names_[order[i]]) + 1);
  uint8_t b[12];
  for (uint32_t i = 0; i < n_ && ok; ++i)
    if (!i || cell(recs_[i]) != cell(recs_[i - 1])) { le32(b, cell(recs_[i])); le32(b + 4, i); out(b, 8); }
  for (uint32_t i = 0; i < n_ && ok; ++i) {
    le32(b, (uint32_t)recs_[i].lat); le32(b + 4, (uint32_t)recs_[i].lon);
    b[8] = recs_[i].brand; b[9] = recs_[i].dir;
    out(b, 10);
  }
  for (uint32_t i = 0; i < n_ && ok; ++i)
    if (recs_[i].dir == kMulti) { le32(b, i); std::memcpy(b + 4, multi_[recs_[i].multi], 8); out(b, 12); }
  return ok;
}
