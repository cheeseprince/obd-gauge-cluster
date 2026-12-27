// gps_view.h — everything the Cameras and GPS status pages draw, gathered once
// per receiver update by gps_app.cpp (core 1). Plain data, so the host snapshot
// tool can render the pages too.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "arrows.h"
#include "heading.h"
#include "map_warp.h"
#include "nmea.h"

struct GpsView {
  GpsFix fix;
  GpsStatus st;
  bool silent = true;     // nothing received for 3 s: unplugged, or no GPS fitted
  bool camData = false;   // a valid camera list is stored
  HeadingMode mode = HeadingMode::NorthUp;
  static constexpr size_t kMaxArrows = 16;
  Arrow arrows[kMaxArrows];
  size_t n = 0;
  const char* rangeLabel = "";
  // Street map behind the arrows, or nullptr: no map on the card, no file for this area,
  // or not drawn yet. It is a larger picture; `warp` picks and turns the part to show.
  const uint16_t* map = nullptr;
  int mapW = 0, mapH = 0;
  MapWarp warp;
  double mPerPx = 0;              // map scale, for the camera dots
  float mapHeading = 0;           // which way is up on the map
  struct Dot { float deg, distM; uint8_t nDirs; uint8_t dirs[8]; };  // dirs: true degrees / 2 the camera faces
  static constexpr size_t kMaxDots = 48;
  const Dot* dots = nullptr;      // every camera in range, nearest first; only with a map
  size_t nDots = 0;
  char camAge[16] = "";   // "[ 9 days ]": age of the camera list, for the menu
  char pos[32] = "";      // "40.7100, -74.0100"
  char when[32] = "";     // "Thu 12/17 07:27 EST"
  int32_t firstFixS = -1; // seconds from power-on to the first fix (-1 = none yet)
  int32_t lastFixS = -1;  // seconds since the last valid position (-1 = never)
  float rate = 0;         // messages per second
  uint32_t seq = 0;       // bumped whenever anything above changed: redraw
};
