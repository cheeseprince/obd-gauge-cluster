// map_warp.h — show an already drawn map from a slightly different place, heading
// or scale, by sliding, turning and stretching the picture.
// Pure C++; host-tested in test/gps/test_map_warp.cpp.
//
// Drawing a map takes a good part of a second; this takes a few hundredths. So the
// map is drawn larger than the screen, only now and then, and every frame in
// between is made here.
#pragma once
#include <stdint.h>

#include "map_render.h"   // MapScene

struct MapWarp {           // screen pixel -> map picture pixel
  float ax = 1, bx = 0, cx = 0;   // x = ax*u + bx*v + cx
  float ay = 0, by = 1, cy = 0;   // y = ay*u + by*v + cy
};

// Metres east and north from `from` to `to` (flat earth: fine for a few miles).
void groundOffset(double fromLat, double fromLon, double toLat, double toLon, float& east, float& north);

// The warp that makes picture `drawn` (picW x picH, its scene at the centre) look
// like it was drawn for `now` on a screen of scrW x scrH.
MapWarp warpFor(const MapScene& now, const MapScene& drawn, int picW, int picH, int scrW, int scrH);

// How far the view has moved from the picture, in the ways that matter for
// deciding when to draw a new one.
struct WarpGap { float px, deg, ratio; };   // centre shift in screen pixels, turn, scale (>= 1)
WarpGap warpGap(const MapScene& now, const MapScene& drawn);

// Fill dst (rows of `stride` pixels, covering screen area x0..x1, y0..y1 inclusive)
// from the picture. Outside the picture it is black.
void warpBlit(const MapWarp& w, const uint16_t* pic, int picW, int picH, uint16_t* dst, int stride,
              int x0, int y0, int x1, int y1);
