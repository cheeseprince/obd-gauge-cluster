// test_profile_nissan: Nissan Frontier D41. The replies below are REAL ones, from
// the OBDb recordings (github.com/OBDb/Nissan-Frontier, tests/test_cases/), with
// the service and PID bytes stripped as the decoders receive them.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "../src/readouts.h"
#include "../src/app_types.h"
#include "../src/vehicle_profile.h"
#include "../src/vehicle_active.h"

extern const VehicleProfile NISSAN_FRONTIER_PROFILE;

static float dec(StatId s, std::initializer_list<uint8_t> b) {
  DecodeCtx ctx{nullptr};
  return READOUTS[(int)s].decode(b.begin(), (int)b.size(), ctx);
}
static bool near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

int main() {
  g_activeProfile = &NISSAN_FRONTIER_PROFILE;
  assert(READOUT_COUNT == (int)StatId::COUNT);
  bool shown[(int)StatId::COUNT] = {false};
  for (int p = 0; p < readoutPageCount(); p++) {
    assert(pageName(p)[0]);
    for (int c = 0; c < 4; c++) if (readoutAt(p, c) >= 0) shown[readoutAt(p, c)] = true;
  }
  assert(readoutPageCount() == 5);
  for (int i = 0; i < READOUT_COUNT; i++) {
    const ReadoutDef& r = READOUTS[i];
    assert(r.decode && r.header < VEHICLE.addressingCount);
    if (r.flags & RF_COMPUTED) assert(r.cmd == nullptr);
    if (r.cmd) assert(isActive(i) && "has a request but is never polled");
    if (shown[i]) assert(r.cmd || (r.flags & RF_COMPUTED));
    // The transmission also answers broadcasts, so only AMBIENT may use one.
    if (r.cmd) assert(r.header == (i == (int)StatId::Ambient ? 1 : 0));
  }
  char b[24];
  assert(!std::strcmp(VEHICLE.addressing[0].emit(0, false, b, sizeof b), "AT SH 7E0\r"));
  assert(!std::strcmp(VEHICLE.addressing[1].emit(0, false, b, sizeof b), "AT SH 7DF\r"));
  assert(!VEHICLE.addressing[0].emit(1, false, b, sizeof b) && !VEHICLE.addressing[1].emit(1, false, b, sizeof b));

  // Computed tiles need their inputs polled.
  for (StatId s : {StatId::ActTq, StatId::RefTq, StatId::Rpm, StatId::FuelRate, StatId::Speed}) assert(isActive((int)s));

  // Refused or unknown on this truck: must stay blank, not guessed.
  for (StatId s : {StatId::Trans, StatId::Gear, StatId::OilP, StatId::Boost, StatId::Egt, StatId::Def}) {
    assert(READOUTS[(int)s].cmd == nullptr && !shown[(int)s]);
  }

  // 2026 truck.
  assert(near(dec(StatId::Coolant, {0x92}), 222.8f, 0.1f));                  // 106 C
  assert(near(dec(StatId::Rpm, {0x32, 0x96}), 3237.5f, 0.01f));
  assert(near(dec(StatId::RefTq, {0x01, 0xA8}), 424.0f, 0.01f));             // Nm
  assert(near(dec(StatId::ActTq, {0xB2}), 53.0f, 0.01f));
  // 016D: 3990 kPa commanded, 5320 kPa ACTUAL. The tile must show the actual one.
  assert(near(dec(StatId::Rail, {0x03,0x01,0x8F,0x02,0x14,0,0,0,0,0,0}), 5320 * 0.1450377f, 0.5f));
  // 2025 truck: 019D 0085 = 2.66 g/s; 2023 truck at idle: 000B = 0.22 g/s.
  assert(near(dec(StatId::FuelRate, {0x00,0x85,0x00,0x85}), 3.396f, 0.01f)); // gph
  assert(near(dec(StatId::FuelRate, {0x00,0x0B,0x00,0x0B}), 0.281f, 0.01f));
  // 22111F: offset 50, not 40. 0x79 = 71 C (2023), 0x8F = 93 C (2025).
  assert(near(dec(StatId::Oil, {0x79}), 159.8f, 0.1f));
  assert(near(dec(StatId::Oil, {0x8F}), 199.4f, 0.1f));

  // Short or padded replies read as nothing, never as a number.
  for (StatId s : {StatId::Coolant, StatId::Oil, StatId::Rail, StatId::FuelRate, StatId::Volts, StatId::Rpm})
    assert(std::isnan(dec(s, {})));
  assert(std::isnan(dec(StatId::Rail, {0x03,0x01,0x8F,0x02})));
  assert(std::isnan(dec(StatId::Rail, {0x01,0x01,0x8F,0x02,0x14})));         // actual pressure not supported
  assert(std::isnan(dec(StatId::FuelRate, {0xFF,0xFF})) && std::isnan(dec(StatId::Oil, {0xFF})));

  printf("test_profile_nissan: ALL PASS\n");
  return 0;
}
