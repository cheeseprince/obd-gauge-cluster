// Host tests for what the gauge build adds to the reused modules: antenna
// status and the RMC counter in nmea.*.
#include <cstdio>
#include <string>

#include "check.h"
#include "nmea.h"

static std::string sentence(const std::string& body) {
  unsigned char cs = 0;
  for (char c : body) cs ^= static_cast<unsigned char>(c);
  char tail[8];
  std::snprintf(tail, sizeof tail, "*%02X\r\n", cs);
  return "$" + body + tail;
}
static void feedAll(NmeaParser& p, const std::string& s) { for (char c : s) p.feed(c); }

int main() {
  {  // the exact antenna sentence this unit sent on the bench, 2026-12-23
    NmeaParser p;
    CHECK(p.status().antenna == AntennaState::Unknown);
    feedAll(p, "$GPTXT,01,01,01,ANTENNA OK*35\r\n");
    CHECK(p.status().antenna == AntennaState::Ok);
    feedAll(p, sentence("GPTXT,01,01,01,ANTENNA OPEN"));
    CHECK(p.status().antenna == AntennaState::Open);
    feedAll(p, sentence("GPTXT,01,01,01,ANTENNA SHORT"));
    CHECK(p.status().antenna == AntennaState::Short);
    feedAll(p, sentence("GPTXT,01,01,02,SOMETHING ELSE"));
    CHECK(p.status().antenna == AntennaState::Short);  // unrelated text changes nothing
    CHECK(p.status().unwanted == 0);                   // antenna text is wanted here
  }
  {  // one count per position sentence, valid or not (drives once-per-fix work)
    NmeaParser p;
    feedAll(p, "$GNRMC,,V,,,,,,,,,,N,V*37\r\n");
    feedAll(p, sentence("GNRMC,201530.000,A,4042.3456,N,07400.4321,W,25.0,87.5,161226,,,A"));
    feedAll(p, sentence("GNGGA,201530.000,4042.3456,N,07400.4321,W,1,07,1.2,80.5,M,-30.0,M,,"));
    CHECK(p.status().rmcCount == 2);
  }
  TEST_MAIN_END();
}
