# Host build of the real firmware UI (ui.cpp + LVGL) -> PPM snapshots.
LVGL   := ../../.pio/libdeps/crowpanel_obd/lvgl
SRC    := ../../src
INC    := ../../include
CC     := cc
CXX    := c++
CFLAGS := -O1 -I. -DLV_CONF_INCLUDE_SIMPLE -I$(INC) -I$(LVGL) -I$(SRC) -w
# FW_DATE is pinned, NOT __DATE__. ui.cpp prints it on the splash screen, so an
# unpinned build re-renders splash_day.png with today's date on every run — a
# spurious binary diff on an image nothing in the change actually touched, and
# it makes byte-comparing the committed renders impossible. The value is a
# label for a doc screenshot, so a fixed string is the honest thing to show.
CXXFLAGS := $(CFLAGS) -std=c++17 -DBOARD_CROWPANEL=1 '-DFW_DATE="(docs)"'

LV_C   := $(shell find $(LVGL)/src -name '*.c')
LV_O   := $(patsubst $(LVGL)/src/%.c,obj/lvgl/%.o,$(LV_C))
# Vehicle profiles are globbed, not listed: vehicle_registry.cpp references every
# profile symbol, so a profile added to src/vehicles/ but missed here breaks the
# link with an undefined reference. That is exactly what happened when the Jeep
# WS profile landed — CI never caught it because CI does not build this tool.
APP_CPP:= $(SRC)/ui.cpp $(SRC)/readouts.cpp $(SRC)/vehicle_active.cpp $(SRC)/vehicle_registry.cpp \
          $(wildcard $(SRC)/vehicles/*.cpp) \
          $(SRC)/gauge_model.cpp $(SRC)/nav_model.cpp \
          $(SRC)/pid_decode.cpp $(SRC)/settings_menu.cpp $(SRC)/rtc.cpp $(SRC)/history.cpp $(SRC)/settings.cpp $(SRC)/alarm_holdoff.cpp $(SRC)/solar.cpp $(SRC)/settings_ui.cpp $(SRC)/alarm_ui.cpp $(SRC)/alarm_font.cpp $(SRC)/touch_layout.cpp $(SRC)/touch_nav.cpp $(SRC)/gps/gps_ui.cpp \
          $(SRC)/gps/format.cpp $(SRC)/gps/label_place.cpp $(SRC)/gps/gps_policy.cpp $(SRC)/gps/geo.cpp \
          $(SRC)/gps/localtime.cpp $(SRC)/gps/arrows.cpp $(SRC)/gps/heading.cpp $(SRC)/gps/camera_db.cpp \
          $(SRC)/gps/map_store.cpp $(SRC)/gps/map_render.cpp $(SRC)/gps/map_warp.cpp main.cpp
APP_O  := $(patsubst %.cpp,obj/app/%.o,$(notdir $(APP_CPP)))

snapshot: $(LV_O) $(APP_O)
	$(CXX) -o $@ $(LV_O) $(APP_O) -lm

obj/lvgl/%.o: $(LVGL)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Every header the app objects can include. Listed wholesale rather than tracked
# per-file with -MMD: 18 translation units rebuild in seconds, and a snapshot
# tool that renders the README images must never be subtly out of date.
APP_H  := $(wildcard $(SRC)/*.h) $(wildcard $(SRC)/gps/*.h) $(wildcard $(SRC)/vehicles/*.h) $(wildcard $(INC)/*.h) Arduino.h

# App objects land in a flat obj/app/ but their sources are spread across $(SRC)
# and $(SRC)/vehicles, so one explicit rule is generated per entry in APP_CPP,
# naming that exact source as the first prerequisite. This rule previously
# declared NO prerequisites at all: once obj/app was populated, make answered
# "'snapshot' is up to date" after any src/ edit and ./snapshot re-emitted the
# OLD pixels — a silent way to commit stale README renders. Keep the
# prerequisites.
#
# Not a pattern rule with .SECONDEXPANSION and $$(filter ...$$*...): on the
# ubuntu-26.04 runner that filter came back empty, so $< fell through to the
# first header in APP_H and every object was "compiled" from alarm_ack.h —
# a precompiled header the linker then rejected. Not vpath either: src/main.cpp
# and this tool's main.cpp share a name, and which one vpath picks would hang
# on lookup order.
define APP_RULE
obj/app/$(notdir $(1:.cpp=.o)): $(1) $(APP_H)
	@mkdir -p obj/app
	$$(CXX) $$(CXXFLAGS) -c $$< -o $$@
endef
$(foreach src,$(APP_CPP),$(eval $(call APP_RULE,$(src))))

clean:
	rm -rf obj snapshot *.ppm
