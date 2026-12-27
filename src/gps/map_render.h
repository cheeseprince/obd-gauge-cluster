// map_render.h — draws the street map into an RGB565 image: areas, roads, names.
// Pure C++; host-tested in test/gps/test_map.cpp. On the device it runs in its
// own low-priority task, so its speed never affects the knob, gauges or alarms.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "map_store.h"

struct MapGlyph {
  const uint8_t* bits = nullptr;  // 4 bits per pixel, packed, high nibble first
  int w = 0, h = 0;
  int x = 0, y = 0;               // top-left of the box from the pen, y down from the text's top
  int adv = 0;
};
struct MapFont {
  virtual ~MapFont() = default;
  virtual bool glyph(char c, char next, MapGlyph& g) = 0;
  virtual int height() const = 0;
};

struct MapScene {
  double lat = 0, lon = 0;   // drawn at the image centre
  double headingDeg = 0;     // this direction is up
  double mPerPx = 1;
  bool night = false;
};

class MapRenderer {
 public:
  // The picture is larger than the 480x320 screen, so that map_warp.h can slide and
  // turn it for a while before a new one is needed. The screen is its middle part.
  static constexpr int kW = 640, kH = 480;
  static constexpr int kScrW = 480, kScrH = 320, kOffX = (kW - kScrW) / 2, kOffY = (kH - kScrH) / 2;
  static constexpr size_t kMaxEdges = 12000;
  static constexpr double kDetailMPerPx = 1.7;   // buildings and driveways from about 700 ft in
  MapRenderer(MapStore& store, MapFont& font, MapStore::Alloc alloc);
  bool ready() const { return edges_ && active_; }

  // Draw into px (kW * kH). Returns the number of tiles that had map data: 0
  // means no map here, and the image is plain background.
  int draw(const MapScene& s, uint16_t* px);

  // Roads narrower than a pixel or two merge into noise: which level and which
  // classes to use at a scale.
  static int levelFor(double mPerPx) { return mPerPx > 6.0 ? 1 : 0; }

 private:
  struct Edge { float x, dx; int16_t y0, y1; };
  struct Xf { float ax, ay, bx, by, cx, cy; };   // tile units -> pixels
  struct Label { float x, y, deg; uint8_t kind; uint8_t len; char text[32]; float room; };
  static constexpr int kMaxLabels = 160, kMaxNames = 1024, kMaxUsed = 400;
  struct Dot { float x, y; };
  struct Scratch {                  // work area: allocated, so a gauge without a map does not pay for it
    const char* text[kMaxNames];    // a tile's names
    uint8_t tlen[kMaxNames];
    Dot used[kMaxUsed];             // spots taken by labels
    float xs[256];                  // crossings on one pixel row
  };

  int tiles(int level, int pass);
  void walk(const MapTile& t, const Xf& x, int pass);
  void fill(uint16_t c);
  void line(float x0, float y0, float x1, float y1, float w, uint16_t c);
  void considerLabel(const float* xy, int n, uint8_t kind, const char* name, int len);
  void drawLabels();
  void glyphs(const Label& l, float ox, float oy, uint16_t c, float cs, float sn, float width);
  float textWidth(const char* s, int len);
  void blend(int x, int y, uint16_t c, int a);  // a: 0..32

  MapStore& store_;
  MapFont& font_;
  uint16_t* px_ = nullptr;
  Edge* edges_ = nullptr;
  uint16_t* active_ = nullptr;
  float* pts_ = nullptr;
  Label* labels_ = nullptr;
  Scratch* scr_ = nullptr;
  size_t nEdges_ = 0;
  int nLabels_ = 0;
  MapScene s_;
};
