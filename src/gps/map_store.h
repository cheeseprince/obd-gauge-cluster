// map_store.h — reads the street map files (made by tools/map/build_map.py) from
// a card, with a small tile cache. Pure C++; host-tested in test/gps/test_map.cpp.
//
// One file per 1-degree square, named by its south-west corner (N40W075.FKM).
// Splitting matters: seeking in one huge file on FAT32 walks its cluster chain.
//
// File, little-endian:
//   "FKM2", i16 lat0, i16 lon0, u16 n0, u16 n1, u32 version (Unix time)
//   u32 offset[n0*n0 + n1*n1 + 100*100 + 1]   tile i is bytes [offset[i], offset[i+1])
//   tiles. Level 0 = n0 x n0 cells (every road), level 1 = n1 x n1 (major roads
//   and simplified areas), level 2 = 100 x 100 (close-up details only: buildings,
//   parking lots, driveways and other service roads). Row-major from the south-west corner.
// Tile:
//   varint nameCount, then per name: u8 length, ASCII bytes
//   features to the end, in drawing order: u8 kind (MapKind), then
//     area (kind < 16):  varint ringCount, rings
//     line (kind >= 16): varint nameIndex (0 = none, else 1-based), one ring
//   ring: varint pointCount, then zigzag-varint dx, dy per point (the first is
//   relative to 0, 0). Units are 1/4096 of the cell, from its south-west corner.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum MapKind : uint8_t {
  kMapPark = 1, kMapForest = 2, kMapWater = 3, kMapParking = 4, kMapBuilding = 5,
  kMapStream = 16, kMapTrack = 17, kMapMinor = 18, kMapTertiary = 19,
  kMapSecondary = 20, kMapPrimary = 21, kMapTrunk = 22, kMapMotorway = 23,
  kMapService = 24,   // numbered last, but drawn below every other road
};

constexpr int kMapUnits = 4096;     // tile units per cell side
constexpr size_t kMapHeader = 16;

// Read `len` bytes at `off` of a named file. False if missing or short.
struct MapIo {
  virtual ~MapIo() = default;
  virtual bool read(const char* name, uint32_t off, void* buf, size_t len) = 0;
};

struct MapTile {
  const uint8_t* data = nullptr;
  uint32_t len = 0;
  double lat0 = 0, lon0 = 0;  // south-west corner, degrees
  double cell = 0;            // side, degrees
};

class MapStore {
 public:
  using Alloc = void* (*)(size_t);  // the device passes a PSRAM allocator
  MapStore(MapIo& io, Alloc alloc) : io_(io), alloc_(alloc) {}

  // The tile of `level` containing (lat, lon). False if there is no map there
  // (or no card); an existing but empty tile returns true with len 0. `t.data`
  // stays valid until kSlots other tiles have been asked for.
  bool tile(int level, double lat, double lon, MapTile& t);

  // Cell side in degrees at a level (fixed for every file the tool writes).
  static double cellDeg(int level) { return level == 0 ? 0.02 : level == 1 ? 0.04 : 0.01; }

  void release();                   // forget() and free the tile buffers
  void forget();                    // card removed or replaced: drop everything
  uint32_t reads() const { return reads_; }

 private:
  static constexpr int kFiles = 4, kSlots = 40;
  static constexpr uint32_t kMaxTile = 512 * 1024;
  struct File { bool used = false, ok = false; int lat = 0, lon = 0; uint32_t* idx = nullptr; uint32_t tick = 0; };
  struct Slot { bool used = false; int level = 0; int32_t gx = 0, gy = 0; uint8_t* buf = nullptr;
                uint32_t cap = 0, len = 0, tick = 0; };
  File* file(int lat, int lon);
  MapIo& io_;
  Alloc alloc_;
  File files_[kFiles];
  Slot slots_[kSlots];
  uint32_t tick_ = 0, reads_ = 0;
};

// Walks a tile's names and features. Every read is bounds-checked, so a damaged
// file ends the walk early instead of reading past the buffer.
class MapReader {
 public:
  MapReader(const uint8_t* d, size_t n) : p_(d), end_(d + n) {}
  bool ok() const { return ok_; }
  bool done() const { return !ok_ || p_ >= end_; }
  uint8_t u8();
  uint32_t varint();
  int32_t zigzag();
  const char* bytes(size_t n);   // nullptr if short
 private:
  const uint8_t *p_, *end_;
  bool ok_ = true;
};
