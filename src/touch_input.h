#pragma once
#include "touch_logic.h"

// touch_input.h — reads the CrowPanel's GT911 touch chip, for a gauge with no knob.
//
// Core-0 input task ONLY: the chip shares its I2C bus with the clock. That is also
// why LovyanGFX's own touch driver is not used, which would read it from core 1.
namespace touchInput {
bool begin();                     // after Wire is up. True if the chip answers
bool read(TouchSample& out);      // false = no usable answer: drop the touch in progress
}  // namespace touchInput
