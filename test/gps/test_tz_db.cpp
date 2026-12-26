// Host tests for src/tz_db.* against test/fixtures/tz_small.bin
// (python3 tools/pack_tz.py fixture with tol=0). Fixture: Los Angeles square
// (-122..-121, 37..38) with a hole that is Phoenix (-121.6..-121.4, 37.4..37.6);
// Denver square (-121..-120, 37..38).
#include <cstdint>
#include <cstdio>
#include <vector>

#include "check.h"
#include "tz_db.h"

int main() {
  std::vector<uint8_t> bin;
  if (FILE* f = std::fopen("fixtures/tz_small.bin", "rb")) {
    int c;
    while ((c = std::fgetc(f)) != EOF) bin.push_back(static_cast<uint8_t>(c));
    std::fclose(f);
  }
  CHECK(bin.size() == 339);

  {  // rejects garbage
    std::vector<uint8_t> bad = bin;
    bad[0] = 'X';
    TzDb db;
    CHECK(!db.open(bad.data(), bad.size()));
    CHECK(!db.open(bin.data(), 10));
  }
  TzDb db;
  CHECK(db.open(bin.data(), bin.size()));
  CHECK(db.zoneCount() == 3);

  const int la = db.find(37.5, -121.8);
  CHECK(la >= 0);
  CHECK(db.zone(la).stdOffsetMin == -480);
  CHECK_STR(db.zone(la).dstAbbr, "PDT");

  const int az = db.find(37.5, -121.5);  // inside LA's hole = Phoenix
  CHECK(az >= 0 && az != la);
  CHECK(db.zone(az).stdOffsetMin == -420);
  CHECK(db.zone(az).dstRule == 0);

  const int den = db.find(37.5, -120.5);
  CHECK(den >= 0);
  CHECK_STR(db.zone(den).dstAbbr, "MDT");

  CHECK(db.find(10.0, 10.0) == -1);   // nowhere: caller keeps the last known zone
  CHECK(db.find(38.5, -121.5) == -1); // just north of the squares
  std::vector<uint8_t> real;
  if (FILE* f = std::fopen("../../data/tz.bin", "rb")) {
    int c;
    while ((c = std::fgetc(f)) != EOF) real.push_back(static_cast<uint8_t>(c));
    std::fclose(f);
  }
  TzDb us;
  CHECK(us.open(real.data(), real.size()));
  // DST flag for a typed-in location: from its zone, if the typed offset agrees.
  CHECK(!us.dstAt(33.4484, -112.0740, -420, true));   // Phoenix: no DST
  CHECK(!us.dstAt(21.3069, -157.8583, -600, true));   // Honolulu: no DST
  CHECK(us.dstAt(34.05, -118.24, -480, false));       // Los Angeles: DST
  CHECK(us.dstAt(33.4484, -112.0740, -480, true));    // offset disagrees: keep the caller's value
  CHECK(!us.dstAt(51.5, -0.12, 0, false));            // outside the US: keep the caller's value
  TEST_MAIN_END();
}
