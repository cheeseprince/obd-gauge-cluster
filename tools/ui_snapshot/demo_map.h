// demo_map.h — an invented street map for the snapshot tool, in the real file format
// (src/gps/map_store.h). It lets the docs picture and the CI image check run without
// any map data. The streets and names do not exist.
#pragma once
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "gps/map_store.h"

class DemoMap : public MapIo {
 public:
  static constexpr double kLat = 40.71, kLon = -74.01;   // the picture is centred here

  DemoMap() {
    // Level 0 tile with every road, level 2 tiles with buildings, around the centre.
    std::vector<std::string> tile(kTiles);
    tile[index(0)] = roads();
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++) tile[index(2, dx, dy)] = buildings(dx, dy);
    file_.assign("FKM2", 4);
    put16(40); put16(-75); put16(50); put16(25); put32(1);
    uint32_t at = 16 + 4 * (kTiles + 1);
    for (const auto& t : tile) { put32(at); at += (uint32_t)t.size(); }
    put32(at);
    for (const auto& t : tile) file_ += t;
  }
  bool read(const char* name, uint32_t off, void* buf, size_t len) override {
    if (std::strcmp(name, "N40W075.FKM") || off + len > file_.size()) return false;
    std::memcpy(buf, file_.data() + off, len);
    return true;
  }

 private:
  using Pts = std::vector<std::pair<int, int>>;
  static constexpr int kTiles = 50 * 50 + 25 * 25 + 100 * 100;
  std::string file_;
  void put16(int v) { file_ += (char)(v & 255); file_ += (char)(v >> 8 & 255); }
  void put32(uint32_t v) { put16((int)(v & 65535)); put16((int)(v >> 16)); }

  // Tile holding the centre (level 0) or a neighbour of it (level 2).
  static size_t index(int level, int dx = 0, int dy = 0) {
    const int per = level == 0 ? 50 : 100, base = level == 0 ? 0 : 50 * 50 + 25 * 25;
    const int row = (int)std::floor((kLat - 40) * per + 1e-6) + dy, col = (int)std::floor((kLon + 75) * per + 1e-6) + dx;
    return (size_t)(base + row * per + col);
  }
  static void vi(std::string& b, uint32_t v) { while (v > 127) { b += (char)(v | 128); v >>= 7; } b += (char)v; }
  static void ring(std::string& b, const Pts& p) {
    vi(b, (uint32_t)p.size());
    int x = 0, y = 0;
    for (const auto& q : p) {
      const int32_t d[2] = {q.first - x, q.second - y};
      for (int32_t v : d) vi(b, ((uint32_t)v << 1) ^ (uint32_t)(v >> 31));
      x = q.first; y = q.second;
    }
  }

  // Units: 4096 = 0.02 degrees (about 1690 m east, 2220 m north). The centre is in the
  // middle of the tile: (2048, 2048).
  static std::string roads() {
    const char* names[] = {"Maple Ave", "Oak St", "Cedar St", "Birch St", "Elm St", "Pine St", "1st St", "2nd St",
                           "3rd St", "4th St", "5th St", "Harbor Rd", "I 900", "Park Blvd"};
    std::string b;
    vi(b, sizeof names / sizeof *names);
    for (const char* n : names) { b += (char)std::strlen(n); b += n; }
    auto area = [&](uint8_t kind, const Pts& p) { b += (char)kind; vi(b, 1); ring(b, p); };
    auto road = [&](uint8_t kind, uint32_t name, const Pts& p) { b += (char)kind; vi(b, name); ring(b, p); };
    area(kMapPark, {{2330, 2130}, {2790, 2130}, {2790, 2400}, {2330, 2400}});
    area(kMapWater, {{0, 0}, {1240, 0}, {1330, 900}, {1290, 1700}, {1390, 2300}, {1350, 3100}, {1460, 4096}, {0, 4096}});
    const int rows[] = {1500, 1680, 1860, 2220, 2400};      // Maple Ave runs between the third and fourth
    for (int i = 0; i < 5; i++) road(kMapMinor, (uint32_t)(2 + i), {{1500, rows[i]}, {3500, rows[i]}});
    for (int i = 0; i < 5; i++) road(kMapMinor, (uint32_t)(7 + i), {{1640 + i * 230, 1200}, {1640 + i * 230, 2900}});
    road(kMapTertiary, 1, {{1420, 2048}, {3600, 2048}});
    road(kMapSecondary, 14, {{2210, 300}, {2210, 3900}});
    road(kMapTertiary, 12, {{1330, 0}, {1420, 900}, {1390, 1700}, {1480, 2300}, {1450, 3100}, {1560, 4096}});
    road(kMapMotorway, 13, {{3000, 0}, {2960, 1200}, {2880, 1900}, {2960, 2700}, {3300, 4096}});
    return b;
  }

  // Rows of houses in one 0.01 degree cell (4096 units: about 845 m east, 1110 m north).
  static std::string buildings(int dx, int dy) {
    std::string b;
    vi(b, 0);
    for (int y = 0; y < 23; y++)
      for (int x = 0; x < 19; x++) {
        const int gx = dx * 4096 + x * 215 + 40, gy = dy * 4096 + y * 180 + 20;   // from the centre cell's corner
        // The centre cell starts at the picture's centre: leave out the river, the park and the main roads.
        const double u = 2048 + gx / 2.0, v = 2048 + gy / 2.0;                     // in level 0 units
        const int s = (x * 7 + y * 13 + dx * 3 + dy * 5) & 3;                      // some variety
        const auto near = [](double a, double c, double d) { return std::fabs(a - c) < d; };
        const double street = std::fmod(v - 1500 + 1800, 180), cross = std::fmod(u - 1640 + 2300, 230);
        if (u < 1530 || u > 2800 || v < 1250 || v > 2850 || near(v, 2048, 26) || near(u, 2210, 40)) continue;
        if (street < 22 || street > 158 || cross < 18 || cross > 205) continue;
        if (u > 2310 && u < 2800 && v > 2110 && v < 2410) continue;
        const int w = 110 + s * 16, h = 70 + ((s * 5) & 3) * 14;
        b += (char)kMapBuilding;
        vi(b, 1);
        const int x0 = x * 215 + 40, y0 = y * 180 + 20;
        ring(b, {{x0, y0}, {x0 + w, y0}, {x0 + w, y0 + h}, {x0, y0 + h}});
      }
    return b;
  }
};
