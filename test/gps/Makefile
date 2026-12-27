# Host tests for the optional GPS (src/gps). Run by the main suite: cd test && make
#   make -C test/gps          build and run every test
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Werror
INC = -I../../src/gps -I../../src
S = ../../src
G = ../../src/gps
HDR = check.h $(wildcard $(G)/*.h) $(wildcard $(S)/*.h)

TESTS = test_geo test_nmea test_localtime test_tz_db test_gps_extra test_gps_policy test_gauge_integration \
        test_arrows test_camera_db test_camera_pack test_data_slot test_format test_heading test_label_place
SRC_test_geo        = test_geo.cpp $(G)/geo.cpp
SRC_test_nmea       = test_nmea.cpp $(G)/nmea.cpp $(G)/localtime.cpp
SRC_test_localtime  = test_localtime.cpp $(G)/localtime.cpp
SRC_test_tz_db      = test_tz_db.cpp $(G)/tz_db.cpp
SRC_test_gps_extra  = test_gps_extra.cpp $(G)/nmea.cpp $(G)/localtime.cpp
SRC_test_gps_policy = test_gps_policy.cpp $(G)/gps_policy.cpp $(G)/localtime.cpp $(G)/geo.cpp $(S)/solar.cpp $(S)/rtc.cpp
SRC_test_gauge_integration = test_gauge_integration.cpp $(S)/solar.cpp $(S)/ntp_time.cpp $(S)/rtc.cpp \
        $(S)/nav_model.cpp $(S)/readouts.cpp $(S)/vehicles/gm_sierra_lz0.cpp $(S)/pid_decode.cpp \
        $(S)/gauge_model.cpp $(S)/vehicle_active.cpp $(S)/settings_menu.cpp
SRC_test_arrows      = test_arrows.cpp $(G)/arrows.cpp $(G)/heading.cpp $(G)/camera_db.cpp $(G)/geo.cpp
SRC_test_camera_db   = test_camera_db.cpp $(G)/camera_db.cpp $(G)/geo.cpp
SRC_test_camera_pack = test_camera_pack.cpp $(G)/camera_pack.cpp $(G)/camera_db.cpp $(G)/geo.cpp
SRC_test_data_slot   = test_data_slot.cpp $(G)/data_slot.cpp
SRC_test_format      = test_format.cpp $(G)/format.cpp
SRC_test_heading     = test_heading.cpp $(G)/heading.cpp
SRC_test_label_place = test_label_place.cpp $(G)/label_place.cpp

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
