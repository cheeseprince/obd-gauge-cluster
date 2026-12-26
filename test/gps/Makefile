# Host tests for the optional GPS (src/gps). Run by the main suite: cd test && make
#   make -C test/gps          build and run every test
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Werror
INC = -I../../src/gps -I../../src
S = ../../src
G = ../../src/gps
HDR = check.h $(wildcard $(G)/*.h) $(wildcard $(S)/*.h)

TESTS = test_geo test_nmea test_localtime test_tz_db test_gps_extra test_gps_policy test_gauge_integration
SRC_test_geo        = test_geo.cpp $(G)/geo.cpp
SRC_test_nmea       = test_nmea.cpp $(G)/nmea.cpp $(G)/localtime.cpp
SRC_test_localtime  = test_localtime.cpp $(G)/localtime.cpp
SRC_test_tz_db      = test_tz_db.cpp $(G)/tz_db.cpp
SRC_test_gps_extra  = test_gps_extra.cpp $(G)/nmea.cpp $(G)/localtime.cpp
SRC_test_gps_policy = test_gps_policy.cpp $(G)/gps_policy.cpp $(G)/localtime.cpp $(G)/geo.cpp $(S)/solar.cpp $(S)/rtc.cpp
SRC_test_gauge_integration = test_gauge_integration.cpp $(S)/solar.cpp $(S)/ntp_time.cpp $(S)/rtc.cpp

all: $(TESTS)
	@set -e; for t in $(TESTS); do ./$$t; done

# One explicit rule per test, not a pattern rule: see tools/ui_snapshot/Makefile
# for how a pattern rule with computed prerequisites failed on a CI runner.
define RULE
$(1): $$(SRC_$(1)) $$(HDR)
	$$(CXX) $$(CXXFLAGS) $$(INC) -o $$@ $$(SRC_$(1))
endef
$(foreach t,$(TESTS),$(eval $(call RULE,$(t))))

.PHONY: all
