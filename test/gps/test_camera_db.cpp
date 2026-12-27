// Host tests for src/gps/camera_db.* against test/gps/fixtures/cams_small.bin
// (built by: python3 tools/gps/pack_cameras.py test/gps/fixtures/cams_small.geojson test/gps/fixtures/cams_small.bin).
//
// Fixture, relative to the "truck" at (40.002, -73.990):
//   #5 no brand   (40.0025,-73.9905)  ~71 m   same cell
//   #1 Flock      (40.0030,-73.9900)  ~111 m  same cell
//   #2 Motorola   (40.0020,-73.9880)  ~170 m  same cell
//   #3 Flock      (39.9995,-73.9900)  ~278 m  NEIGHBOUR cell (lat boundary at 40.000)
//   #4 Flock      (40.0200,-73.9900)  ~2 km
//   #6/#7 Alaska  (61.2,-149.9) and 1.5 km east (neighbour lon cell)
#include <cstdint>
#include <cstdio>
#include <vector>

#include "camera_db.h"
#include "check.h"

static std::vector<uint8_t> load(const char* path) {
  std::vector<uint8_t> v;
  if (FILE* f = std::fopen(path, "rb")) {
    int c;
    while ((c = std::fgetc(f)) != EOF) v.push_back(static_cast<uint8_t>(c));
    std::fclose(f);
  }
  return v;
}

int main() {
  const std::vector<uint8_t> bin = load("fixtures/cams_small.bin");
  CHECK(bin.size() == 192);

  {  // open_rejects_bad_magic (and a truncated buffer)
    std::vector<uint8_t> bad = bin;
    bad[0] = 'X';
    CameraDb db;
    CHECK(!db.open(bad.data(), bad.size()));
    CHECK(!db.open(bin.data(), 20));
  }

  CameraDb db;
  CHECK(db.open(bin.data(), bin.size()));
  CHECK(db.count() == 8);
  CameraHit hits[16];

  {  // query_same_cell: nearest first
    const size_t n = db.query(40.002, -73.990, 402.3, hits, 16);
    CHECK(n == 4);
    CHECK_NEAR(hits[0].distM, 70.9, 2.0);
    CHECK_NEAR(hits[1].distM, 111.2, 2.0);
    CHECK_NEAR(hits[2].distM, 170.4, 2.0);
    CHECK_STR(db.brandName(hits[1].brand), "Flock Safety");
    CHECK_STR(db.brandName(hits[2].brand), "Motorola Solutions");
    CHECK_NEAR(hits[1].bearingDeg, 0.0, 0.5);   // due north
    CHECK_NEAR(hits[2].bearingDeg, 90.0, 0.5);  // due east
  }
  {  // query_finds_neighbour_cell: #3 sits across the 40.000 lat cell boundary
    const size_t n = db.query(40.002, -73.990, 402.3, hits, 16);
    CHECK(n == 4);
    CHECK_NEAR(hits[3].distM, 278.0, 2.0);
    CHECK_NEAR(hits[3].bearingDeg, 180.0, 0.5);
  }
  {  // query_excludes_far: the 2 km camera is outside 1 mile
    const size_t n = db.query(40.002, -73.990, 1609.344, hits, 16);
    CHECK(n == 4);
  }
  {  // maxOut keeps the NEAREST, not the first found
    const size_t n = db.query(40.002, -73.990, 1609.344, hits, 2);
    CHECK(n == 2);
    CHECK_NEAR(hits[0].distM, 70.9, 2.0);
    CHECK_NEAR(hits[1].distM, 111.2, 2.0);
  }
  {  // query_high_latitude_1mi: Alaska, 1.5 km east is in the neighbouring lon cell
    const size_t n = db.query(61.2, -149.9, 1609.344, hits, 16);
    CHECK(n == 2);
    CHECK_NEAR(hits[1].distM, 1500.0, 15.0);
  }
  {  // unknown_brand_name
    db.query(40.002, -73.990, 402.3, hits, 16);
    CHECK_STR(db.brandName(hits[0].brand), "Unknown");
    CHECK_STR(db.brandName(250), "Unknown");  // out of range -> safe fallback
  }
  {  // nowhere near any camera
    CHECK(db.query(10.0, 10.0, 1609.344, hits, 16) == 0);
  }
  {  // FLK2: the way each camera faces (fixtures/cams_dir.*, tools/gps/pack_cameras.py)
    const std::vector<uint8_t> v2 = load("fixtures/cams_dir.bin");
    CameraDb d2;
    CHECK(d2.open(v2.data(), v2.size()));
    CHECK(!d2.open(v2.data(), v2.size() - 1));
    CHECK(d2.open(v2.data(), v2.size()));
    CHECK(d2.count() == 8);
    CameraHit h[8];
    CHECK(d2.query(40.002, -73.990, 500, h, 8) == 4);          // nearest first: #5, #1, #2, #3
    uint8_t a[8];
    CHECK(d2.directions(h[0], a) == 1 && a[0] == 0);            // 359.5 rounds to north
    CHECK(d2.directions(h[1], a) == 1 && a[0] * 2 == 90);
    CHECK(d2.directions(h[2], a) == 0);                         // a lone 0 is a default, not north
    CHECK(d2.directions(h[3], a) == 3 && a[1] * 2 == 176 && a[2] * 2 == 40);
    CHECK(d2.query(40.0201, -73.990, 100, h, 8) == 1 && d2.directions(h[0], a) == 1 && a[0] == 0);  // 0 and "N"
    CHECK(db.query(40.002, -73.990, 500, h, 8) == 4 && db.directions(h[0], a) == 0);   // FLK1 still reads
  }
  TEST_MAIN_END();
}
