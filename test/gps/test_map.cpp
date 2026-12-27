// Host tests for src/gps/map_store.* and map_render.*, on a small map built here.
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "map_render.h"

using Bytes = std::vector<uint8_t>;
static void vi(Bytes& b, uint32_t v) { while (v > 127) { b.push_back((uint8_t)(v | 128)); v >>= 7; } b.push_back((uint8_t)v); }
static void zz(Bytes& b, int32_t v) { vi(b, ((uint32_t)v << 1) ^ (uint32_t)(v >> 31)); }
static void ring(Bytes& b, std::vector<std::pair<int, int>> p) {
  vi(b, (uint32_t)p.size());
  int x = 0, y = 0;
  for (auto& q : p) { zz(b, q.first - x); zz(b, q.second - y); x = q.first; y = q.second; }
}

struct MemIo : MapIo {
  std::map<std::string, Bytes> files;
  int reads = 0;
  bool read(const char* n, uint32_t off, void* buf, size_t len) override {
    ++reads;
    auto f = files.find(n);
    if (f == files.end() || off + len > f->second.size()) return false;
    std::memcpy(buf, f->second.data() + off, len);
    return true;
  }
};
// A file with one tile's worth of data: level 0 at cell (row, col), or level 2.
static Bytes makeFile(int lat, int lon, int row, int col, const Bytes& tile, bool detail = false) {
  const uint32_t at = detail ? (uint32_t)(3125 + row * 100 + col) : (uint32_t)(row * 50 + col);
  Bytes f(16 + 13126 * 4);
  std::memcpy(f.data(), "FKM2", 4);
  const int16_t la = (int16_t)lat, lo = (int16_t)lon; const uint16_t a = 50, b = 25;
  std::memcpy(&f[4], &la, 2); std::memcpy(&f[6], &lo, 2); std::memcpy(&f[8], &a, 2); std::memcpy(&f[10], &b, 2);
  const uint32_t base = (uint32_t)f.size();
  for (uint32_t i = 0; i < 13126; i++) {
    const uint32_t o = base + (i > at ? (uint32_t)tile.size() : 0);
    std::memcpy(&f[16 + 4 * i], &o, 4);
  }
  f.insert(f.end(), tile.begin(), tile.end());
  return f;
}
struct NoFont : MapFont {
  bool glyph(char, char, MapGlyph& g) override { static const uint8_t solid[32] = {255,255,255,255,255,255,255,255,255,255,255,255,
      255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255}; g = {solid, 6, 10, 1, 2, 8}; return true; }
  int height() const override { return 14; }
};

int main() {
  // Tile (row 16, col 48) of N40W075 = 40.32..40.34, -74.04..-74.02. Centre 40.33, -74.03.
  Bytes t;
  vi(t, 1); t.push_back(7); for (char c : std::string("Main St")) t.push_back((uint8_t)c);
  t.push_back(kMapWater); vi(t, 2);                               // lake over the west half, with an island
  ring(t, {{0, 0}, {2048, 0}, {2048, 4096}, {0, 4096}});
  ring(t, {{1400, 1900}, {1600, 1900}, {1600, 2200}, {1400, 2200}});
  t.push_back(kMapPrimary); vi(t, 1); ring(t, {{0, 2600}, {4096, 2600}});   // east-west road, north of centre
  MemIo io;
  io.files["N40W075.FKM"] = makeFile(40, -75, 16, 48, t);

  {
    MapStore st(io, std::malloc);
    MapTile m;
    CHECK(st.tile(0, 40.33, -74.03, m));
    CHECK(m.len == t.size());
    CHECK_NEAR(m.lat0, 40.32, 1e-9);
    CHECK_NEAR(m.lon0, -74.04, 1e-9);
    const int n = io.reads;
    CHECK(st.tile(0, 40.321, -74.021, m) && io.reads == n);      // cached
    CHECK(st.tile(0, 40.35, -74.03, m) && m.len == 0);           // empty tile
    CHECK(!st.tile(0, 39.5, -74.03, m));                         // no file for that square
    const int k = io.reads;
    CHECK(!st.tile(0, 39.5, -74.03, m) && io.reads == k);        // and not asked for again
    st.forget();
    CHECK(st.tile(0, 40.33, -74.03, m) && io.reads > k);
  }
  MapStore st(io, std::malloc);
  NoFont font;
  MapRenderer r(st, font, std::malloc);
  std::vector<uint16_t> px(MapRenderer::kW * MapRenderer::kH);
  auto at = [&](int x, int y) { return px[(y + MapRenderer::kOffY) * MapRenderer::kW + x + MapRenderer::kOffX]; };  // screen position
  MapScene s;
  s.lat = 40.33; s.lon = -74.03; s.mPerPx = 2.7;
  CHECK(r.draw(s, px.data()) >= 1);
  const uint16_t water = at(20, 250);
  CHECK(water != 0);                                              // west = left = water
  CHECK(at(460, 250) == 0);                                       // east = land
  // Island centre: 548 units west of centre = 0.0026758 deg = 227 m = 84 px left.
  CHECK(at(240 - 84, 160) == 0);
  // Road 552 units north = 0.0026953 deg = 299 m = 111 px up.
  CHECK(at(400, 160 - 111) != 0 && at(400, 160 - 111) != water);
  CHECK(at(400, 160 - 100) == 0);
  s.headingDeg = 90;                                              // facing east: west is now behind (down)
  r.draw(s, px.data());
  CHECK(at(300, 300) == water && at(300, 20) == 0);
  CHECK(at(240 - 111, 60) != 0);                                  // north is on the left

  {  // buildings: only when zoomed in. Level-2 cell (33, 97) = 40.33..40.34, -74.03..-74.02
    Bytes b;
    vi(b, 0); b.push_back(kMapBuilding); vi(b, 1); ring(b, {{0, 0}, {800, 0}, {800, 800}, {0, 800}});  // 165 x 217 m
    MemIo io4; io4.files["N40W075.FKM"] = makeFile(40, -75, 33, 97, b, true);
    MapStore st4(io4, std::malloc); MapRenderer r4(st4, font, std::malloc);
    MapScene q; q.lat = 40.33; q.lon = -74.03; q.mPerPx = 1.0;
    CHECK(r4.draw(q, px.data()) >= 1);
    CHECK(at(240 + 60, 160 - 60) != 0 && at(240 - 60, 160 - 60) == 0 && at(240 + 60, 160 + 60) == 0);
    q.mPerPx = 2.7;
    r4.draw(q, px.data());
    CHECK(at(240 + 20, 160 - 20) == 0);
  }

  // Damaged data must neither crash nor hang: truncate and scribble the tile.
  for (size_t cut = 0; cut < t.size(); cut++) {
    Bytes bad(t.begin(), t.begin() + (long)cut);
    MapReader rd(bad.data(), bad.size());
    MemIo io2; io2.files["N40W075.FKM"] = makeFile(40, -75, 16, 48, bad);
    MapStore st2(io2, std::malloc); MapRenderer r2(st2, font, std::malloc); r2.draw(s, px.data());
    Bytes scr = t; scr[cut] ^= 0xFF;
    MemIo io3; io3.files["N40W075.FKM"] = makeFile(40, -75, 16, 48, scr);
    MapStore st3(io3, std::malloc); MapRenderer r3(st3, font, std::malloc); r3.draw(s, px.data());
  }
  CHECK(true);
  s.lat = 10;                                                     // no map there
  CHECK(r.draw(s, px.data()) == 0 && at(240, 160) == 0);
  TEST_MAIN_END();
}
