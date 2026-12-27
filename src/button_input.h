#pragma once
#include "nav_model.h"

// Navigation input device interface.
//
// The name is historical: this was the PCF8574 button-expander driver on the
// retired Elecrow board. It is now the INTERFACE that navigation input
// implements, and the one implementation that ships is encoder_input.cpp: the
// Modulino rotary encoder on the CrowPanel Advance, or its touch panel if there is
// no encoder. The namespace is kept
// as buttonInput:: because main.cpp and the UI call through it; renaming it
// would churn several files to no functional end.
//
// Call begin() once in setup(). update(navState) is normally called from a
// dedicated core-0 task (see main.cpp) so input polling never stalls behind the
// LVGL render/flush on core 1. NavState is shared across cores, so the device
// read is done lock-free and only the NavState mutation is guarded by a
// spinlock; the render core wraps its own NavState access in lockNav()/unlockNav().

namespace buttonInput {

// Bring up the input device and auto-discover it on I2C.
// Logs found/not-found status over Serial.
void begin();

// Poll the device and drive NavState (guarded). No-op if none was found.
void update(NavState& s);

// RTC service, same core-0 task as update() but independent of it, so the clock
// works with no knob fitted. Refreshes NavState's cached clock about once a
// second and performs writes queued by requestRtcSet().
void serviceRtc(NavState& s);

// Set the RTC from another core. The RTC shares its I2C bus with the knob, so
// only the core-0 task may touch it.
void requestRtcSet(const DateTime& t);

// Same, but wait for the result (up to 1 s). True if written and read back.
bool setRtcAndWait(const DateTime& t);

// Returns true if the knob was detected during begin().
bool present();

// Returns true if the touch panel answered. Fixed at begin().
bool touchFound();

// With a knob, touch works in the settings only, unless this is on. Without one, always.
void setTouchPages(bool on);

// A card (start-up picture, Version, a WiFi flow) covers the whole screen, so
// nothing under it may be pressed. Set by core 1. A tap or a press on it is reported once.
void setCard(bool shown);
bool consumeCardTap();

// Cross-core spinlock guarding the shared NavState. The render core brackets its
// NavState reads/writes (snapshot, touch tap-select) with these.
void lockNav();
void unlockNav();

}  // namespace buttonInput
