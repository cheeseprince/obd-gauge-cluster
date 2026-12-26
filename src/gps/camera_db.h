// camera_db.h — read-only view over the packed camera file ("FLK2", or the older
// "FLK1" without directions; see tools/gps/pack_cameras.py) and a radius query.
// Pure C++ (no Arduino); host-tested in test/gps/test_camera_db.cpp. On the device
// the buffer is memory-mapped flash (data_slot.h), so nothing is copied.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct CameraHit {
  double distM;       // metres from the query point
  double bearingDeg;  // true bearing from the query point to the camera, [0, 360)
  uint8_t brand;      // index for CameraDb::brandName()
  uint8_t dir = 255;  // raw direction code: use CameraDb::directions()
  uint32_t rec = 0;   // record number
};

class CameraDb {
 public:
  // Validate the header and section offsets. False if the buffer is not a
  // well-formed camera file; the object is then unusable.
  bool open(const uint8_t* data, size_t len);

  uint32_t count() const { return count_; }

  // Brand name for an index; "Unknown" for index 0 or anything out of range.
  const char* brandName(uint8_t idx) const;

  // Which ways a camera faces: fills out[] with degrees true / 2 (0..179) and
  // returns how many. 0 = not known (always, for the older FLK1 files).
  int directions(const CameraHit& h, uint8_t out[8]) const;

  // Cameras within radiusM of (lat, lon), nearest first. Scans the 3x3 grid
  // cells around the point, so radiusM must be <= 1 mile (the cell size
  // guarantees coverage up to that). Keeps the maxOut NEAREST hits.
  size_t query(double lat, double lon, double radiusM, CameraHit* out, size_t maxOut) const;

 private:
  static constexpr int kMaxBrands = 256;
  const uint8_t* data_ = nullptr;
  size_t len_ = 0;
  uint32_t count_ = 0, cellCount_ = 0, brandCount_ = 0;
  int32_t cellDegE6_ = 0;
  uint32_t cellOff_ = 0, recOff_ = 0;
  uint32_t recSize_ = 9, multiOff_ = 0, multiCount_ = 0;
  uint32_t brandOff_ = 0;

  uint32_t cellIdAt(uint32_t i) const;
  uint32_t cellFirstAt(uint32_t i) const;
  // Index of cellId in the sorted cell table, or -1 if that cell is empty.
  long findCell(uint32_t cellId) const;
};
