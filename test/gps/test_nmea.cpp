// Host tests for src/nmea.* — RMC/GGA parsing, checksums, and void/empty sentences.
#include <string>

#include "check.h"
#include "nmea.h"

// Wrap a sentence body (between '$' and '*') with '$', a correct checksum and CRLF.
static std::string sentence(const std::string& body) {
  unsigned char cs = 0;
  for (char c : body) cs ^= static_cast<unsigned char>(c);
  char tail[8];
  std::snprintf(tail, sizeof tail, "*%02X\r\n", cs);
  return "$" + body + tail;
}

// Feed every character; return true if any sentence reported a change.
static bool feedAll(NmeaParser& p, const std::string& s) {
  bool changed = false;
  for (char c : s) changed |= p.feed(c);
  return changed;
}

static const std::string kRmcValid =
    "GNRMC,201530.000,A,4042.3456,N,07400.4321,W,25.0,87.5,161226,,,A";

int main() {
  {  // rmc_valid_fix
    NmeaParser p;
    CHECK(feedAll(p, sentence(kRmcValid)));
    CHECK(p.fix().valid);
    CHECK_NEAR(p.fix().lat, 40.705760, 1e-6);
    CHECK_NEAR(p.fix().lon, -74.007202, 1e-6);
    CHECK_NEAR(p.fix().speedMph, 28.7695, 1e-3);
    CHECK_NEAR(p.fix().courseDeg, 87.5, 1e-9);
    CHECK(p.fix().courseValid);
  }
  {  // rmc_void_is_not_a_fix: a valid fix followed by status V clears validity
    NmeaParser p;
    feedAll(p, sentence(kRmcValid));
    feedAll(p, sentence("GNRMC,201531.000,V,4042.3456,N,07400.4321,W,25.0,87.5,161226,,,N"));
    CHECK(!p.fix().valid);
  }
  {  // empty_fields_not_a_fix: the exact sentence the bench GPS sent indoors
    NmeaParser p;
    feedAll(p, "$GNRMC,,V,,,,,,,,,,N,V*37\r\n");
    CHECK(!p.fix().valid);
  }
  {  // bad_checksum_rejected: wrong checksum leaves fix() unchanged
    NmeaParser p;
    CHECK(!feedAll(p, "$" + kRmcValid + "*00\r\n"));
    CHECK(!p.fix().valid);
  }
  {  // missing checksum rejected too
    NmeaParser p;
    CHECK(!feedAll(p, "$" + kRmcValid + "\r\n"));
    CHECK(!p.fix().valid);
  }
  {  // gga_sats
    NmeaParser p;
    feedAll(p, sentence("GNGGA,201530.000,4042.3456,N,07400.4321,W,1,07,1.2,80.0,M,-30.0,M,,"));
    CHECK(p.fix().satsUsed == 7);
  }
  {  // course_missing_when_stopped
    NmeaParser p;
    feedAll(p, sentence("GNRMC,201530.000,A,4042.3456,N,07400.4321,W,0.0,,161226,,,A"));
    CHECK(p.fix().valid);
    CHECK(!p.fix().courseValid);
  }
  {  // stale_fix_expires: no valid RMC for > 3 s -> currentFix() is not valid (review I1)
    NmeaParser p;
    for (char c : sentence(kRmcValid)) p.feed(c, 1000);
    CHECK(p.currentFix(1000).valid);
    CHECK(p.currentFix(3999).valid);     // 2.999 s old: still good
    CHECK(!p.currentFix(4001).valid);    // 3.001 s old: stale
    // Other sentences (GGA) keep arriving but do not refresh the position.
    for (char c : sentence("GNGGA,201530.000,4042.3456,N,07400.4321,W,1,07,1.2,80.0,M,-30.0,M,,")) p.feed(c, 3900);
    CHECK(!p.currentFix(4001).valid);
    // A fresh RMC revives it.
    for (char c : sentence(kRmcValid)) p.feed(c, 5000);
    CHECK(p.currentFix(5000).valid);
  }
  {  // rmc_time: UTC date/time from RMC fields 1 and 9 (GNU date: 1797452130)
    NmeaParser p;
    feedAll(p, sentence(kRmcValid));
    CHECK(p.fix().timeValid);
    CHECK(p.fix().utcUnix == 1797452130);
  }
  {  // time is kept even before a position fix (status V with a time)
    NmeaParser p;
    feedAll(p, sentence("GNRMC,201530.000,V,,,,,,,161226,,,N"));  // date is field 9
    CHECK(!p.fix().valid);
    CHECK(p.fix().timeValid);
  }
  {  // the empty indoor sentence carries no time
    NmeaParser p;
    feedAll(p, "$GNRMC,,V,,,,,,,,,,N,V*37\r\n");
    CHECK(!p.fix().timeValid);
  }
  {  // gsv_bench: the exact sentences the bench GPS sent (1 GPS sat, no BeiDou)
    NmeaParser p;
    feedAll(p, "$GPGSV,1,1,01,25,,,27,0*66\r\n");
    feedAll(p, "$BDGSV,1,1,00,0*74\r\n");
    CHECK(p.status().gps.inView == 1);
    CHECK(p.status().gps.count == 1);
    CHECK(p.status().gps.sats[0].prn == 25);
    CHECK(p.status().gps.sats[0].snr == 27);
    CHECK(p.status().beidou.inView == 0);
  }
  {  // gsv_multi_message: 2 messages, 6 sats; a new message 1 restarts the list
    NmeaParser p;
    feedAll(p, sentence("GPGSV,2,1,06,01,40,083,46,02,17,308,41,12,07,344,39,14,22,228,45,0"));
    feedAll(p, sentence("GPGSV,2,2,06,17,10,050,,19,30,120,33,0"));
    CHECK(p.status().gps.inView == 6);
    CHECK(p.status().gps.count == 6);
    CHECK(p.status().gps.sats[4].prn == 17 && p.status().gps.sats[4].snr == 0);  // in view, not tracked
    CHECK(p.status().gps.sats[5].snr == 33);
    feedAll(p, sentence("GPGSV,1,1,01,25,,,27,0"));
    CHECK(p.status().gps.count == 1);
  }
  {  // gsv_constellations: GL = GLONASS, GA = Galileo, GB = BeiDou too
    NmeaParser p;
    feedAll(p, sentence("GLGSV,1,1,01,70,45,100,30,1"));
    feedAll(p, sentence("GAGSV,1,1,01,05,45,100,31,7"));
    feedAll(p, sentence("GBGSV,1,1,01,08,45,100,32,1"));
    CHECK(p.status().glonass.count == 1 && p.status().glonass.sats[0].snr == 30);
    CHECK(p.status().galileo.count == 1 && p.status().galileo.sats[0].snr == 31);
    CHECK(p.status().beidou.count == 1 && p.status().beidou.sats[0].snr == 32);
  }
  {  // gsa: fix type and HDOP (bench: no fix, 25.5)
    NmeaParser p;
    feedAll(p, "$GNGSA,A,1,,,,,,,,,,,,,25.5,25.5,25.5,4*04\r\n");
    CHECK(p.status().fixType == 1);
    CHECK_NEAR(p.status().hdop, 25.5, 1e-9);
    feedAll(p, sentence("GNGSA,A,3,01,02,12,14,,,,,,,,,1.8,1.1,1.4,1"));
    CHECK(p.status().fixType == 3);
    CHECK_NEAR(p.status().hdop, 1.1, 1e-9);
  }
  {  // gga_altitude
    NmeaParser p;
    feedAll(p, sentence("GNGGA,201530.000,4042.3456,N,07400.4321,W,1,07,1.2,80.5,M,-30.0,M,,"));
    CHECK(p.status().altValid);
    CHECK_NEAR(p.status().altitudeM, 80.5, 1e-9);
  }
  {  // counters: good sentences of any type, and checksum failures
    NmeaParser p;
    feedAll(p, "$GPGSV,1,1,01,25,,,27,0*66\r\n");
    feedAll(p, "$" + kRmcValid + "*00\r\n");
    feedAll(p, sentence(kRmcValid));
    CHECK(p.status().sentences == 2);
    CHECK(p.status().checksumErrors == 1);
  }
  {  // nmeaCommand: checksums match the Air530Z manual's own examples
    char buf[96];
    nmeaCommand("PCAS04,3", buf, sizeof buf);  CHECK_STR(buf, "$PCAS04,3*1A\r\n");
    nmeaCommand("PCAS01,5", buf, sizeof buf);  CHECK_STR(buf, "$PCAS01,5*19\r\n");
    nmeaCommand("PCAS10,0", buf, sizeof buf);  CHECK_STR(buf, "$PCAS10,0*1C\r\n");
    // The manual prints "$PCAS03,1,1,1,1,1,1,1,1,0,0,1,1,1*33", a shortened line: *33 is
    // the checksum of the full 18-field form with the reserved fields left empty.
    nmeaCommand("PCAS03,1,1,1,1,1,1,1,1,0,0,,,1,1,,,,1", buf, sizeof buf);
    CHECK_STR(buf, "$PCAS03,1,1,1,1,1,1,1,1,0,0,,,1,1,,,,1*33\r\n");
  }
  {  // unwanted sentences (GLL/VTG/ZDA, not the antenna text) are counted, so the firmware can tell the
     // receiver forgot its output config (e.g. it reset) and send it again
    NmeaParser p;
    feedAll(p, sentence("GNGLL,4042.3456,N,07400.4321,W,201530.000,A,A"));
    feedAll(p, sentence("GNVTG,87.5,T,,M,25.0,N,46.3,K,A"));
    feedAll(p, sentence("GNZDA,201530.000,16,12,2026,00,00"));
    feedAll(p, "$GPTXT,01,01,01,ANTENNA OK*35\r\n");
    feedAll(p, sentence(kRmcValid));
    CHECK(p.status().unwanted == 3);
  }
  {  // never had a fix -> not valid at any time
    NmeaParser p;
    CHECK(!p.currentFix(0).valid);
    CHECK(!p.currentFix(100000).valid);
  }
  {  // overlong garbage line is dropped, then a good sentence still parses
    NmeaParser p;
    feedAll(p, "$" + std::string(300, 'X') + "\r\n");
    feedAll(p, sentence(kRmcValid));
    CHECK(p.fix().valid);
  }
  TEST_MAIN_END();
}
