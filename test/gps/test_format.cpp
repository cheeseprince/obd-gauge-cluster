// Host tests for src/gps/format.* — distance label text.
#include "check.h"
#include "format.h"

static const char* fmt(double m) {
  static char buf[16];
  formatDistance(m, buf, sizeof buf);
  return buf;
}

int main() {
  CHECK_STR(fmt(402.3), "0.25 mi");
  CHECK_STR(fmt(160.9344), "0.10 mi");
  CHECK_STR(fmt(1609.344), "1.00 mi");
  CHECK_STR(fmt(150.0), "490 ft");   // 492.1 ft -> nearest 10
  CHECK_STR(fmt(45.72), "150 ft");
  CHECK_STR(fmt(0.0), "0 ft");
  TEST_MAIN_END();
}
