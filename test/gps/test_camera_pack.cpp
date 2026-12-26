// Host tests for src/gps/camera_pack.*. The reference is tools/gps/pack_cameras.py:
// fixtures/cams_dir.bin was made by it from fixtures/cams_dir.geojson.
// Full-size check: CAM_JSON=cameras.geojson CAM_BIN=cameras.bin ./test_camera_pack
#include <cstdlib>
#include <string>
#include <vector>

#include "camera_db.h"
#include "camera_pack.h"
#include "check.h"

using Bytes = std::vector<uint8_t>;
static Bytes load(const char* p) {
  Bytes v;
  if (FILE* f = std::fopen(p, "rb")) {
    uint8_t b[65536];
    for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) v.insert(v.end(), b, b + n);
    std::fclose(f);
  }
  return v;
}
static bool sink(void* c, const uint8_t* d, size_t n) { auto& v = *static_cast<Bytes*>(c); v.insert(v.end(), d, d + n); return true; }
static bool pack(const std::string& s, size_t step, Bytes& out) {
  CameraPacker p(std::malloc);
  out.clear();
  for (size_t i = 0; i < s.size(); i += step) if (!p.feed(s.data() + i, std::min(step, s.size() - i))) return false;
  uint32_t size;
  return p.finish(sink, &out, size) && size == out.size();
}

int main() {
  const Bytes j = load("fixtures/cams_dir.geojson"), want = load("fixtures/cams_dir.bin");
  const std::string s(j.begin(), j.end());
  Bytes got;
  for (size_t step : {1, 7, 1000, 1000000}) { CHECK(pack(s, step, got)); CHECK(got == want); }  // any chunking

  // A cut-off download never produces a file, wherever it is cut.
  int made = 0;
  for (size_t n = 0; n + 2 < s.size(); n += 3) made += pack(s.substr(0, n), 64, got);
  CHECK(made == 0);
  CHECK(!pack("<html>Service unavailable</html>", 100, got));
  CHECK(!pack("{\"features\":[]}", 100, got));              // no cameras: not a usable list

  // Escapes, nesting we do not know, null values, non-points and a sink that fails.
  const std::string odd = "{\"x\":[1,{\"brand\":\"no\"}],\"features\":[{\"properties\":{\"brand\":\"Caf\\u00e9 \\\"A\\\"\",\"direction\":null,"
      "\"tags\":{\"direction\":45,\"list\":[1,2]}},\"geometry\":{\"type\":\"Point\",\"coordinates\":[-73.5,40.25,12]}},"
      "{\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[1,2],[3,4]]},\"properties\":{}},"
      "{\"geometry\":null,\"properties\":null}]}";
  CHECK(pack(odd, 5, got));
  CameraDb db;
  CHECK(db.open(got.data(), got.size()) && db.count() == 1);
  CHECK_STR(db.brandName(1), "Caf\xC3\xA9 \"A\"");
  CameraHit h[2];
  uint8_t d[8];
  CHECK(db.query(40.25, -73.5, 10, h, 2) == 1 && db.directions(h[0], d) == 0);
  {
    CameraPacker p(std::malloc);
    p.feed(s.data(), s.size());
    uint32_t size;
    CHECK(!p.finish([](void*, const uint8_t*, size_t) { return false; }, nullptr, size));
  }

  if (const char* big = std::getenv("CAM_JSON")) {
    const Bytes bj = load(big), bw = load(std::getenv("CAM_BIN"));
    CHECK(!bw.empty());
    CHECK(pack(std::string(bj.begin(), bj.end()), 4096, got));
    CHECK(got == bw);
    std::printf("full list: %zu bytes, %s\n", got.size(), got == bw ? "identical" : "DIFFERENT");
  }
  TEST_MAIN_END();
}
