// ============================================================================
//  Nissan Frontier (D41, 2022-26; 3.8L VQ38DD V6, 9-speed automatic).
//  PRELIMINARY: built from OTHER PEOPLE'S recordings, not from a scan of ours.
//
//  Source: the OBDb project, github.com/OBDb/Nissan-Frontier (CC BY-SA 4.0),
//  read 2026-12-26. Its tests/test_cases/<year>/ folders hold replies captured
//  from real trucks. Every request below was answered by a 2026 truck there,
//  except OIL (2023 and 2025 only). See docs/NISSAN-STATUS.md.
//
//  Two things follow from the recordings:
//   * The transmission controller answers broadcast (7DF) requests too, with its
//     own copy of coolant, RPM, speed and others. So the engine is asked
//     directly at 7E0. AMBIENT is the exception: on the 2026 truck it was only
//     recorded on the broadcast address.
//   * TRANS is blank ON PURPOSE. The known transmission request (7E1, 2101) was
//     refused by 2023, 2025 and 2026 trucks.
//
//  Alarms are off except COOLANT and VOLTS, inherited from Standard+: Nissan
//  publishes no numeric limits in the owner's manual.
// ============================================================================
#include "readouts.h"
#include "pid_decode.h"
#include "vehicle_profile.h"
#include <cstdio>

// --- standard Mode-01 decoders (each profile TU keeps its own thin wrappers) ---
static float nTempF(const uint8_t* d, int n, const DecodeCtx&)  { return (n>0 && d[0]!=0xFF) ? cToF(decodeTempC(d[0])) : NAN; }
static float nVolts(const uint8_t* d, int n, const DecodeCtx&)  { if (n<2) return NAN; float v=decodeModuleVolts(d[0], d[1]); return (v<6.0f||v>18.0f)?NAN:v; }
static float nRpm  (const uint8_t* d, int n, const DecodeCtx&)  { return n>1 ? decodeRpm(d[0], d[1]) : NAN; }
static float nSpeed(const uint8_t* d, int n, const DecodeCtx&)  { return n>0 ? kphToMph(decodeSpeedKph(d[0])) : NAN; }
static float nPct  (const uint8_t* d, int n, const DecodeCtx&)  { return n>0 ? decodeLoadPct(d[0]) : NAN; }   // A*100/255: load, throttle, fuel level
static float nMaf  (const uint8_t* d, int n, const DecodeCtx&)  { return n>1 ? decodeMafGps(d[0], d[1]) : NAN; }
static float nBaro (const uint8_t* d, int n, const DecodeCtx&)  { return n>0 ? decodeMapKpa(d[0]) : NAN; }
static float nActTq(const uint8_t* d, int n, const DecodeCtx&)  { return n>0 ? decodeTorquePct(d[0]) : NAN; }
static float nRefTq(const uint8_t* d, int n, const DecodeCtx&)  { return n>1 ? decodeRefTorqueNm(d[0], d[1]) : NAN; }
static float nNone (const uint8_t*, int, const DecodeCtx&)      { return NAN; }

// 016D, fuel pressure control: [0] what is supported, [1..2] commanded and
// [3..4] ACTUAL rail pressure, x10 kPa. This truck does not have the older 0123.
static float nRailPsi(const uint8_t* d, int n, const DecodeCtx&) {
  if (n < 5 || !(d[0] & 0x02)) return NAN;     // bit 1: actual pressure supported
  return decodeRailPsi(d[3], d[4]);
}
// 019D, engine fuel rate: [0..1] x0.02 g/s. Also in place of the older 015E.
// Grams to gallons needs a density: 0.745 kg/L, typical US E10. Winter and
// summer fuel differ by about 2 %, so MPG carries that error.
static float nFuelGph(const uint8_t* d, int n, const DecodeCtx&) {
  if (n < 2 || (d[0] == 0xFF && d[1] == 0xFF)) return NAN;
  const float gramsPerSec = ((d[0] * 256) + d[1]) * 0.02f;
  return gramsPerSec * 3600.0f / (745.0f * 3.785411784f);
}
// 22111F, "variable valve timing oil temperature": A - 50 C. Note 50, not the
// usual 40. Recorded 44..93 C on 2023 and 2025 trucks; no 2026 reply was
// recorded either way, so this tile may stay blank there.
static float nOilF(const uint8_t* d, int n, const DecodeCtx&) {
  return (n > 0 && d[0] != 0xFF) ? cToF((float)d[0] - 50.0f) : NAN;
}

#define T(wh,ch,wl,cl) Thresholds{wh,ch,wl,cl}
static const float NA = NAN;

// Row order MUST match StatId. Header 0 = 7E0 (engine), 1 = 7DF (broadcast).
static const ReadoutDef NISSAN_READOUTS[] = {
  // name        unit           dec  thr               full   cmd       hdr tier decode    quantity
  {"TRANS",     "\xC2\xB0""F",  0,   T(NA,NA,NA,NA),   300,   nullptr,  0,  1,  nNone,    Quantity::Temp},     // 7E1 2101 REFUSED on 2023/2025/2026
  {"OIL",       "\xC2\xB0""F",  0,   T(NA,NA,NA,NA),   300,   "22111F", 0,  1,  nOilF,    Quantity::Temp},     // 2023 + 2025 only; unknown on 2026
  {"BOOST",     "psi",          1,   T(NA,NA,NA,NA),   30,    nullptr,  0,  0,  nNone,    Quantity::Press},    // naturally aspirated
  {"COOLANT",   "\xC2\xB0""F",  0,   T(242,255,NA,NA), 300,   "0105",   0,  1,  nTempF,   Quantity::Temp},     // limits: see standard_plus.cpp
  {"VOLTS",     "V",            1,   T(NA,NA,11.0f,10.2f),18, "0142",   0,  1,  nVolts,   Quantity::None},
  {"INTAKE",    "\xC2\xB0""F",  0,   T(NA,NA,NA,NA),   300,   "010F",   0,  1,  nTempF,   Quantity::Temp},
  {"RPM",       "",             0,   T(NA,NA,NA,NA),   7000,  "010C",   0,  0,  nRpm,     Quantity::None},
  {"SPEED",     "mph",          0,   T(NA,NA,NA,NA),   120,   "010D",   0,  0,  nSpeed,   Quantity::Speed},
  {"EGT",       "\xC2\xB0""F",  0,   T(NA,NA,NA,NA),   1600,  nullptr,  0,  1,  nNone,    Quantity::Temp},     // catalyst temp (013C) exists but is not EGT
  {"DPF dP",    "kPa",          1,   T(NA,NA,NA,NA),   70,    nullptr,  0,  1,  nNone,    Quantity::None},     // gasoline
  {"FUEL RATE", "gph",          1,   T(NA,NA,NA,NA),   30,    "019D",   0,  1,  nFuelGph, Quantity::Flow},     // also drives MPG
  {"LOAD",      "%",            0,   T(NA,NA,NA,NA),   100,   "0104",   0,  0,  nPct,     Quantity::None},
  {"MPG",       "",             1,   T(NA,NA,NA,NA),   40,    nullptr,  0,  1,  nNone,    Quantity::None, RF_COMPUTED},
  {"MPG AVG",   "",             1,   T(NA,NA,NA,NA),   40,    nullptr,  0,  1,  nNone,    Quantity::None, RF_COMPUTED},
  {"GAL/100",   "",             1,   T(NA,NA,NA,NA),   15,    nullptr,  0,  1,  nNone,    Quantity::None, RF_COMPUTED},
  {"L/100km",   "",             1,   T(NA,NA,NA,NA),   25,    nullptr,  0,  1,  nNone,    Quantity::None, RF_COMPUTED},
  {"RAIL",      "psi",          0,   T(NA,NA,NA,NA),   3000,  "016D",   0,  1,  nRailPsi, Quantity::PressHi},  // direct injection: 770..1500 psi recorded
  {"HP",        "hp",           0,   T(NA,NA,NA,NA),   400,   nullptr,  0,  1,  nNone,    Quantity::None, RF_COMPUTED},
  {"DEF",       "%",            0,   T(NA,NA,NA,NA),   100,   nullptr,  0,  1,  nNone,    Quantity::None},     // gasoline
  {"FUEL%",     "%",            0,   T(NA,NA,NA,NA),   100,   "012F",   0,  1,  nPct,     Quantity::None},
  {"DSL+",      "gal",          1,   T(NA,NA,NA,NA),   30,    nullptr,  0,  1,  nNone,    Quantity::Vol,  RF_COMPUTED},
  {"DEF+",      "gal",          1,   T(NA,NA,NA,NA),   6,     nullptr,  0,  1,  nNone,    Quantity::Vol,  RF_COMPUTED},
  {"TORQUE",    "%",            0,   T(NA,NA,NA,NA),   100,   "0162",   0,  0,  nActTq,   Quantity::None},     // HP input
  {"RefTq",     "",             0,   T(NA,NA,NA,NA),   700,   "0163",   0,  2,  nRefTq,   Quantity::None},     // HP input; 424 Nm on every recording
  {"BARO",      "kPa",          0,   T(NA,NA,NA,NA),   110,   "0133",   0,  2,  nBaro,    Quantity::None},
  {"MAF",       "g/s",          0,   T(NA,NA,NA,NA),   400,   "0110",   0,  1,  nMaf,     Quantity::None},
  {"AMBIENT",   "\xC2\xB0""F",  0,   T(NA,NA,NA,NA),   150,   "0146",   1,  2,  nTempF,   Quantity::Temp},     // broadcast: see the header comment
  {"EGR",       "%",            0,   T(NA,NA,NA,NA),   100,   nullptr,  0,  1,  nNone,    Quantity::None},     // not in the recordings
  {"PEDAL",     "%",            0,   T(NA,NA,NA,NA),   100,   "0111",   0,  0,  nPct,     Quantity::None},     // throttle position, as on every profile
  {"CAC",       "\xC2\xB0""F",  0,   T(NA,NA,NA,NA),   400,   nullptr,  0,  1,  nNone,    Quantity::Temp},     // naturally aspirated
  {"NOx",       "ppm",          0,   T(NA,NA,NA,NA),   2000,  nullptr,  0,  1,  nNone,    Quantity::None},     // gasoline
  {"OIL P",     "psi",          0,   T(NA,NA,NA,NA),   80,    nullptr,  0,  0,  nNone,    Quantity::Press},    // no request known
  {"GEAR",      "",             0,   T(NA,NA,NA,NA),   10,    nullptr,  0,  0,  nNone,    Quantity::None},     // no request known
};
static_assert(sizeof(NISSAN_READOUTS)/sizeof(NISSAN_READOUTS[0]) == (size_t)STAT_COUNT,
              "NISSAN_READOUTS row count must equal StatId::COUNT");

static const char* nissanEmitEcm(int step, bool, char*, size_t)       { return step == 0 ? "AT SH 7E0\r" : nullptr; }
static const char* nissanEmitBroadcast(int step, bool, char*, size_t) { return step == 0 ? "AT SH 7DF\r" : nullptr; }
static const AddressingDef NISSAN_ADDRESSING[] = {
  { "7E0/ecm", nissanEmitEcm },         // header 0
  { "7DF",     nissanEmitBroadcast },   // header 1
};
static constexpr int NISSAN_ADDRESSING_COUNT = (int)(sizeof(NISSAN_ADDRESSING)/sizeof(NISSAN_ADDRESSING[0]));

static const StatId NISSAN_PAGES[][4] = {
  { StatId::Rpm,     StatId::Speed,  StatId::Load,     StatId::Pedal     },  // ENGINE
  { StatId::Coolant, StatId::Oil,    StatId::Intake,   StatId::Ambient   },  // THERMAL
  { StatId::Hp,      StatId::ActTq,  StatId::Rail,     StatId::Maf       },  // POWER
  { StatId::MpgInst, StatId::MpgAvg, StatId::FuelRate, StatId::FuelLevel },  // TRIP
  { StatId::Volts,   StatId::Baro,   StatId::Gal100mi, StatId::L100km    },  // MISCELLANEOUS
};
static const char* const NISSAN_PAGE_NAMES[] = { "ENGINE", "THERMAL", "POWER", "TRIP", "MISCELLANEOUS" };
static const StatId NISSAN_HELPERS[] = { StatId::RefTq };   // input to HP, not worth a tile

static constexpr int LAYOUT_PAGE_COUNT   = (int)(sizeof(NISSAN_PAGES)   / sizeof(NISSAN_PAGES[0]));
static constexpr int LAYOUT_HELPER_COUNT = (int)(sizeof(NISSAN_HELPERS) / sizeof(NISSAN_HELPERS[0]));
static_assert(sizeof(NISSAN_PAGE_NAMES)/sizeof(NISSAN_PAGE_NAMES[0]) == (size_t)LAYOUT_PAGE_COUNT,
              "NISSAN_PAGE_NAMES must have one entry per NISSAN_PAGES row");

// `extern` on the definition is required for external linkage (see generic_obd.cpp).
extern const VehicleProfile NISSAN_FRONTIER_PROFILE = {
  "Nissan Frontier",
  "3.8L V6",
  0.0f, 0.0f,             // capacities feed only the DIESEL/DEF FILL rows, not shown here
  NISSAN_READOUTS,
  { NISSAN_PAGES, LAYOUT_PAGE_COUNT, NISSAN_PAGE_NAMES, NISSAN_HELPERS, LAYOUT_HELPER_COUNT },
  NISSAN_ADDRESSING, NISSAN_ADDRESSING_COUNT,
};
