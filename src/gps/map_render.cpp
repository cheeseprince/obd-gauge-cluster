// map_render.cpp — see map_render.h.
#include "map_render.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr int kMaxPts = 4096;               // longest line handled in one piece
constexpr float kPi = 3.14159265f;
constexpr uint16_t rgb(uint32_t c) {
  return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}
struct Style { uint16_t day, night; float w; };   // w = width in pixels at 2.7 m/px (0.25 mi range)

// Dark, so the arrows and distances stand out. The real panel shows dark tones
// brighter and bluer than a monitor does, so areas are darker and warmer than they
// look right in the preview tool.
Style style(uint8_t k) {
  switch (k) {
    case kMapPark:      return {rgb(0x0C2E12), rgb(0x061208), 0};
    case kMapForest:    return {rgb(0x0A2618), rgb(0x061208), 0};
    case kMapWater:     return {rgb(0x0E2F52), rgb(0x06121F), 0};
    case kMapParking:   return {rgb(0x101010), rgb(0x0C0600), 0};
    case kMapBuilding:  return {rgb(0x202018), rgb(0x1A0D00), 0};
    case kMapService:   return {rgb(0x303028), rgb(0x301800), 1.0f};
    case kMapStream:    return {rgb(0x1A4A78), rgb(0x0A1C30), 1.2f};
    case kMapTrack:     return {rgb(0x5A4A34), rgb(0x3A2208), 1.0f};
    case kMapMinor:     return {rgb(0x4A4E55), rgb(0x4A2600), 2.0f};
    case kMapTertiary:  return {rgb(0x666B73), rgb(0x5C3000), 3.0f};
    case kMapSecondary: return {rgb(0x7C828B), rgb(0x6E3A00), 4.0f};
    case kMapPrimary:   return {rgb(0x969CA5), rgb(0x804300), 4.5f};
    case kMapTrunk:     return {rgb(0xA8A088), rgb(0x904C00), 5.0f};
    default:            return {rgb(0xB8A878), rgb(0xA05400), 6.0f};
  }
}
}  // namespace

MapRenderer::MapRenderer(MapStore& store, MapFont& font, MapStore::Alloc alloc) : store_(store), font_(font) {
  edges_ = static_cast<Edge*>(alloc(kMaxEdges * sizeof(Edge)));
  active_ = static_cast<uint16_t*>(alloc(kMaxEdges * sizeof(uint16_t)));
  pts_ = static_cast<float*>(alloc(kMaxPts * 2 * sizeof(float)));
  labels_ = static_cast<Label*>(alloc(kMaxLabels * sizeof(Label)));
  scr_ = static_cast<Scratch*>(alloc(sizeof(Scratch)));
  if (!pts_ || !labels_ || !scr_) edges_ = nullptr;   // ready() = false
}

void MapRenderer::blend(int x, int y, uint16_t c, int a) {
  if (a <= 0 || x < 0 || y < 0 || x >= kW || y >= kH) return;
  uint16_t& p = px_[y * kW + x];
  if (a >= 32) { p = c; return; }
  // Both colours spread out so one multiply handles all three channels.
  const uint32_t m = 0x07E0F81F;
  const uint32_t f = (c | ((uint32_t)c << 16)) & m, b = (p | ((uint32_t)p << 16)) & m;
  const uint32_t r = ((((f - b) * a) >> 5) + b) & m;
  p = (uint16_t)(r | (r >> 16));
}

// Even-odd fill of the collected edges, so holes (islands) need no special case.
void MapRenderer::fill(uint16_t c) {
  std::sort(edges_, edges_ + nEdges_, [](const Edge& a, const Edge& b) { return a.y0 < b.y0; });
  size_t next = 0, na = 0;
  float* const xs = scr_->xs;
  for (int y = nEdges_ ? edges_[0].y0 : kH; y < kH; y++) {
    while (next < nEdges_ && edges_[next].y0 <= y) active_[na++] = (uint16_t)next++;
    int nx = 0;
    size_t keep = 0;
    for (size_t i = 0; i < na; i++) {
      const Edge& e = edges_[active_[i]];
      if (y >= e.y1) continue;
      active_[keep++] = active_[i];
      if (nx < 256) xs[nx++] = e.x + e.dx * (float)(y - e.y0);
    }
    na = keep;
    if (!na && next >= nEdges_) break;
    std::sort(xs, xs + nx);
    for (int i = 0; i + 1 < nx; i += 2) {
      const int a = std::max(0, (int)std::ceil(xs[i] - 0.5f)), b = std::min(kW, (int)std::ceil(xs[i + 1] - 0.5f));
      if (b > a) std::fill(px_ + y * kW + a, px_ + y * kW + b, c);
    }
  }
  nEdges_ = 0;
}

// Anti-aliased thick line: step along the longer axis, cover the short span across.
void MapRenderer::line(float x0, float y0, float x1, float y1, float w, uint16_t c) {
  const float m = w + 2;
  if (std::max(x0, x1) < -m || std::max(y0, y1) < -m || std::min(x0, x1) > kW + m || std::min(y0, y1) > kH + m) return;
  const bool steep = std::fabs(y1 - y0) > std::fabs(x1 - x0);
  if (steep) { std::swap(x0, y0); std::swap(x1, y1); }
  if (x0 > x1) { std::swap(x0, x1); std::swap(y0, y1); }
  const float dx = x1 - x0, k = dx > 1e-3f ? (y1 - y0) / dx : 0;
  const float cosA = 1.0f / std::sqrt(1 + k * k), half = w * 0.5f, span = (half + 0.5f) / cosA;
  const float ext = half * 0.7f;            // rounds joints between segments
  const int lim = steep ? kH : kW;
  const int a = std::max(0, (int)std::ceil(x0 - ext - 0.5f)), b = std::min(lim - 1, (int)std::floor(x1 + ext + 0.5f));
  for (int i = a; i <= b; i++) {
    const float mid = y0 + k * (i - x0);
    const int j0 = (int)std::ceil(mid - span), j1 = (int)std::floor(mid + span);
    for (int j = j0; j <= j1; j++) {
      const float cov = half + 0.5f - std::fabs(j - mid) * cosA;
      const int al = cov >= 1 ? 32 : (int)(cov * 32);
      if (steep) blend(j, i, c, al); else blend(i, j, c, al);
    }
  }
}

// Pass 0: areas. Pass 1: lines, thin to thick in file order, and label spots.
void MapRenderer::walk(const MapTile& t, const Xf& x, int pass) {
  MapReader r(t.data, t.len);
  const uint32_t names = r.varint();
  // Name positions, looked up by index. Tiles hold a few hundred at most.
  const char** const text = scr_->text;
  uint8_t* const tlen = scr_->tlen;
  for (uint32_t i = 0; i < names && r.ok(); i++) {
    const uint8_t n = r.u8();
    const char* s = r.bytes(n);
    if (i < kMaxNames) { text[i] = s; tlen[i] = n; }
  }
  const float scale = std::min(3.0f, std::max(0.55f, (float)std::sqrt(2.7 / s_.mPerPx)));
  while (!r.done()) {
    const uint8_t kind = r.u8();
    const bool area = kind < 16;
    const Style st = style(kind);
    const uint16_t c = s_.night ? st.night : st.day;
    const uint32_t head = r.varint();
    const uint32_t rings = area ? head : 1, name = area ? 0 : head;
    nEdges_ = 0;
    for (uint32_t k = 0; k < rings && r.ok(); k++) {
      const uint32_t n = r.varint();
      int32_t ux = 0, uy = 0;
      float px = 0, py = 0, fx = 0, fy = 0;
      int np = 0;
      for (uint32_t i = 0; i <= n && r.ok(); i++) {
        float qx, qy;
        if (i < n) {
          ux += r.zigzag(); uy += r.zigzag();
          if (!r.ok()) break;
          if (pass != (area ? 0 : 1)) continue;
          qx = x.ax * ux + x.bx * uy + x.cx;
          qy = x.ay * ux + x.by * uy + x.cy;
        } else {                       // close an area's ring
          if (!area || pass != 0) break;
          qx = fx; qy = fy;
        }
        if (i == 0) { fx = qx; fy = qy; }
        else if (area) {
          float ax = px, ay = py, bx = qx, by = qy;
          if (ay > by) { std::swap(ax, bx); std::swap(ay, by); }
          const int y0 = std::max(0, (int)std::ceil(ay - 0.5f)), y1 = std::min(kH, (int)std::ceil(by - 0.5f));
          if (y1 > y0 && nEdges_ < kMaxEdges) {
            const float d = (bx - ax) / (by - ay);
            edges_[nEdges_++] = {ax + d * (y0 + 0.5f - ay), d, (int16_t)y0, (int16_t)y1};
          }
        } else {
          line(px, py, qx, qy, std::max(1.0f, st.w * scale), c);
        }
        px = qx; py = qy;
        if (!area && np < kMaxPts) { pts_[np * 2] = qx; pts_[np * 2 + 1] = qy; np++; }
      }
      if (!area && pass == 1 && name && name <= names && name <= kMaxNames && text[name - 1])
        considerLabel(pts_, np, kind, text[name - 1], tlen[name - 1]);
    }
    if (area && pass == 0 && nEdges_) fill(c);
  }
}

float MapRenderer::textWidth(const char* s, int len) {
  float w = 0;
  MapGlyph g;
  for (int i = 0; i < len; i++) if (font_.glyph(s[i], i + 1 < len ? s[i + 1] : 0, g)) w += g.adv;
  return w;
}

// Find the longest nearly straight, visible stretch of a road and remember it.
void MapRenderer::considerLabel(const float* p, int n, uint8_t kind, const char* name, int len) {
  if (kind < kMapMinor || kind == kMapService || len < 2 || len > 31) return;
  if (kind == kMapMinor && s_.mPerPx > 3.0) return;         // small streets only at 0.1 and 0.25 mi
  if (kind == kMapTertiary && s_.mPerPx > 6.0) return;
  auto vis = [](float x, float y) { return x > kOffX + 8 && x < kW - kOffX - 8 && y > kOffY + 10 && y < kH - kOffY - 10; };
  float best = 0, bx = 0, by = 0, bd = 0;
  for (int i = 0; i + 1 < n;) {
    int j = i + 1;
    for (; j + 1 < n; j++) {                                 // extend while it stays within 3 px of straight
      const float dx = p[2 * j + 2] - p[2 * i], dy = p[2 * j + 3] - p[2 * i + 1], L = std::sqrt(dx * dx + dy * dy);
      if (L < 1) break;
      bool straight = true;
      for (int k = i + 1; k <= j && straight; k++)
        straight = std::fabs((p[2 * k] - p[2 * i]) * dy - (p[2 * k + 1] - p[2 * i + 1]) * dx) / L < 3;
      if (!straight || j - i > 40) break;
    }
    // Clip the chord to the visible area by sampling along it.
    const float x0 = p[2 * i], y0 = p[2 * i + 1], dx = p[2 * j] - x0, dy = p[2 * j + 1] - y0;
    float ta = 2, tb = -1;
    for (int k = 0; k <= 32; k++) {
      const float t = k / 32.0f;
      if (vis(x0 + dx * t, y0 + dy * t)) { ta = std::min(ta, t); tb = std::max(tb, t); }
    }
    const float L = tb > ta ? (tb - ta) * std::sqrt(dx * dx + dy * dy) : 0;
    if (L > best) {
      best = L;
      bx = x0 + dx * (ta + tb) * 0.5f; by = y0 + dy * (ta + tb) * 0.5f;
      bd = std::atan2(dy, dx);
    }
    i = j;
  }
  if (best < 30) return;
  int slot = nLabels_;
  if (nLabels_ < kMaxLabels) nLabels_++;
  else {                                                     // full: replace the least important
    slot = 0;
    for (int i = 1; i < nLabels_; i++)
      if (labels_[i].kind < labels_[slot].kind || (labels_[i].kind == labels_[slot].kind && labels_[i].room < labels_[slot].room)) slot = i;
    if (labels_[slot].kind > kind || (labels_[slot].kind == kind && labels_[slot].room >= best)) return;
  }
  Label& l = labels_[slot];
  if (bd > kPi / 2) bd -= kPi;                               // never upside down
  if (bd <= -kPi / 2) bd += kPi;
  l.x = bx; l.y = by; l.deg = bd; l.kind = kind; l.len = (uint8_t)len; l.room = best;
  std::memcpy(l.text, name, len);
  l.text[len] = 0;
}

void MapRenderer::glyphs(const Label& l, float ox, float oy, uint16_t c, float cs, float sn, float width) {
  float pen = -width / 2;
  const float top = -font_.height() / 2.0f;
  for (int i = 0; i < l.len; i++) {
    MapGlyph g;
    if (!font_.glyph(l.text[i], i + 1 < l.len ? l.text[i + 1] : 0, g)) continue;
    if (g.bits && g.w && g.h) {
      const float gx = pen + g.x + g.w / 2.0f, gy = top + g.y + g.h / 2.0f;       // box centre, unrotated
      const float px = l.x + ox + gx * cs - gy * sn, py = l.y + oy + gx * sn + gy * cs;
      const float hw = (std::fabs(cs) * g.w + std::fabs(sn) * g.h) / 2 + 1, hh = (std::fabs(sn) * g.w + std::fabs(cs) * g.h) / 2 + 1;
      for (int y = (int)std::floor(py - hh); y <= (int)std::ceil(py + hh); y++)
        for (int x = (int)std::floor(px - hw); x <= (int)std::ceil(px + hw); x++) {
          const float dx = x - px, dy = y - py;
          const float u = dx * cs + dy * sn + g.w / 2.0f - 0.5f, v = -dx * sn + dy * cs + g.h / 2.0f - 0.5f;
          const int iu = (int)std::floor(u), iv = (int)std::floor(v);
          if (iu < -1 || iv < -1 || iu >= g.w || iv >= g.h) continue;
          auto at = [&](int a, int b) -> float {
            if (a < 0 || b < 0 || a >= g.w || b >= g.h) return 0;
            const int o = b * g.w + a;
            return (o & 1) ? g.bits[o >> 1] & 15 : g.bits[o >> 1] >> 4;
          };
          const float fu = u - iu, fv = v - iv;
          const float cov = (at(iu, iv) * (1 - fu) + at(iu + 1, iv) * fu) * (1 - fv) +
                            (at(iu, iv + 1) * (1 - fu) + at(iu + 1, iv + 1) * fu) * fv;
          blend(x, y, c, (int)(cov * (32.0f / 15) + 0.5f));
        }
    }
    pen += g.adv;
  }
}

// Most important roads first; skip a label that would touch one already placed,
// the truck, or the corner texts.
void MapRenderer::drawLabels() {
  std::sort(labels_, labels_ + nLabels_, [](const Label& a, const Label& b) {
    return a.kind != b.kind ? a.kind > b.kind : a.room > b.room; });
  Dot* const used = scr_->used;
  int drawn[24];
  int nu = 0, nd = 0;
  const float gap = font_.height() + 3.0f;
  for (int i = 0; i < nLabels_ && nd < 24; i++) {
    Label l = labels_[i];
    const float w = textWidth(l.text, l.len);
    if (w > l.room + 24) continue;                           // must roughly fit its road
    // Middle of the road first, then towards either end: the middle of the road
    // being driven is under the truck.
    const float cx = l.x, cy = l.y, slack = std::max(0.0f, (l.room - w) / 2);
    static const float spots[5] = {0, 0.5f, -0.5f, 0.95f, -0.95f};
    for (const float at : spots) {
      l.x = cx + at * slack * std::cos(l.deg);
      l.y = cy + at * slack * std::sin(l.deg);
      bool ok = true;
      for (int k = 0; k < nd && ok; k++) {                     // the same road again, close by
        const Label& o = labels_[drawn[k]];
        ok = std::strcmp(o.text, l.text) != 0 || std::hypot(o.x - l.x, o.y - l.y) > 260;
      }
      const float cs = std::cos(l.deg), sn = std::sin(l.deg);
      const int steps = std::max(1, (int)(w / 10));
      for (int k = 0; k <= steps && ok; k++) {
        const float d = w * ((float)k / steps - 0.5f), x = l.x + d * cs, y = l.y + d * sn;
        const float u = x - kOffX, v = y - kOffY;            // on the screen
        if (u < 4 || v < 8 || u > kScrW - 4 || v > kScrH - 8 || std::hypot(u - kScrW / 2, v - kScrH / 2) < 34 ||
            (v < 30 && (u < 100 || u > kScrW - 108)) || (v > kScrH - 48 && (u > kScrW - 172 || u < 308))) ok = false;
        for (int j = 0; j < nu && ok; j++) ok = std::hypot(used[j].x - x, used[j].y - y) > gap;
      }
      if (!ok || nu + steps + 1 > kMaxUsed) continue;
      for (int k = 0; k <= steps; k++) {
        const float d = w * ((float)k / steps - 0.5f);
        used[nu++] = {l.x + d * cs, l.y + d * sn};
      }
      labels_[i].x = l.x; labels_[i].y = l.y;                  // for the same-name check above
      drawn[nd++] = i;
      static const float halo[4][2] = {{-1.2f, 0}, {1.2f, 0}, {0, -1.2f}, {0, 1.2f}};
      for (const auto& h : halo) glyphs(l, h[0], h[1], 0, cs, sn, w);
      glyphs(l, 0, 0, s_.night ? rgb(0xD06400) : rgb(0xE8E8E8), cs, sn, w);
      break;
    }
  }
}

int MapRenderer::draw(const MapScene& s, uint16_t* px) {
  s_ = s;
  px_ = px;
  nLabels_ = 0;
  std::fill(px, px + kW * kH, (uint16_t)0);
  if (!ready()) return 0;
  const int level = levelFor(s.mPerPx);
  const int found = tiles(level, 0);                  // areas
  const bool details = s.mPerPx <= kDetailMPerPx;
  if (details) { tiles(2, 0); tiles(2, 1); }          // parking, buildings, then driveways
  tiles(level, 1);                                    // roads and names
  drawLabels();
  return found;
}

// One pass over every tile of a level that can touch the image.
int MapRenderer::tiles(int level, int pass) {
  const MapScene& s = s_;
  const double cell = MapStore::cellDeg(level);
  const double mLat = 111132.95 - 559.85 * std::cos(2 * s.lat * kPi / 180);        // metres per degree
  const double mLon = 111412.84 * std::cos(s.lat * kPi / 180) - 93.5 * std::cos(3 * s.lat * kPi / 180);
  const double reach = std::hypot(kW / 2.0, kH / 2.0) * s.mPerPx;                  // centre to corner
  const double h = s.headingDeg * kPi / 180, ch = std::cos(h), sh = std::sin(h);
  const int ry = (int)std::ceil(reach / (cell * mLat)), rx = (int)std::ceil(reach / (cell * mLon));
  int found = 0;
  for (int iy = -ry; iy <= ry; iy++)
    for (int ix = -rx; ix <= rx; ix++) {
      // Skip tiles whose circle cannot touch the image.
      MapTile t;
      const double clat = (std::floor((s.lat + 90) / cell + 1e-9) + iy + 0.5) * cell - 90;
      const double clon = (std::floor((s.lon + 180) / cell + 1e-9) + ix + 0.5) * cell - 180;
      const double ce = (clon - s.lon) * mLon, cn = (clat - s.lat) * mLat;
      const double half = std::hypot(cell * mLat, cell * mLon) / 2 / s.mPerPx;
      const double sx = (ce * ch - cn * sh) / s.mPerPx, sy = -(ce * sh + cn * ch) / s.mPerPx;
      if (std::fabs(sx) > kW / 2 + half || std::fabs(sy) > kH / 2 + half) continue;
      if (!store_.tile(level, clat, clon, t)) continue;
      found++;
      if (!t.len) continue;
      const double ue = t.cell * mLon / kMapUnits / s.mPerPx, un = t.cell * mLat / kMapUnits / s.mPerPx;
      const double oe = (t.lon0 - s.lon) * mLon / s.mPerPx, on = (t.lat0 - s.lat) * mLat / s.mPerPx;
      Xf x;
      x.ax = (float)(ue * ch);  x.bx = (float)(-un * sh); x.cx = (float)(kW / 2.0 + oe * ch - on * sh);
      x.ay = (float)(-ue * sh); x.by = (float)(-un * ch); x.cy = (float)(kH / 2.0 - oe * sh - on * ch);
      walk(t, x, pass);
    }
  return found;
}
