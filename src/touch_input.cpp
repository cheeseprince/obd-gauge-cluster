// touch_input.cpp — see touch_input.h.
#include "touch_input.h"

#include <Arduino.h>
#include <Wire.h>

namespace {

// The chip picks its address from the level of its INT pin at reset. 0x14 measured on
// a CrowPanel Advance 3.5" V1.4; 0x5D is the other one it can have.
constexpr uint8_t kAddrs[] = {0x14, 0x5D};
constexpr uint16_t kProductId = 0x8140, kStatus = 0x814E;   // status, then point 1
uint8_t g_addr = 0;
TouchFinger g_finger;

bool readReg(uint8_t addr, uint16_t reg, uint8_t* b, size_t n) {
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)addr, (int)n) != (int)n) return false;
  for (size_t i = 0; i < n; i++) b[i] = (uint8_t)Wire.read();
  return true;
}

// Tell the chip its report was taken; it holds the next one back until then.
void taken() {
  Wire.beginTransmission(g_addr);
  Wire.write((uint8_t)(kStatus >> 8));
  Wire.write((uint8_t)kStatus);
  Wire.write((uint8_t)0);
  Wire.endTransmission();
}

}  // namespace

namespace touchInput {

bool begin() {
  g_addr = 0;
  uint8_t id[3];
  for (uint8_t a : kAddrs)
    if (readReg(a, kProductId, id, 3) && id[0] == '9' && id[1] == '1' && id[2] == '1') { g_addr = a; break; }
  if (g_addr) taken();             // drop anything from before start-up
  return g_addr != 0;
}

bool read(TouchSample& out) {
  uint8_t b[9];                    // status, point 1: id, x, y, size
  if (!g_addr || !readReg(g_addr, kStatus, b, sizeof b)) return false;
  const uint32_t now = millis();
  if (!(b[0] & 0x80)) return g_finger.quiet(now, out);
  taken();
  // The panel is mounted sideways: 320 wide, 480 tall.
  const int x = constrain(479 - (b[4] | b[5] << 8), 0, 479), y = constrain(b[2] | b[3] << 8, 0, 319);
  return g_finger.report(b[0] & 0x0F, b[1], (int16_t)x, (int16_t)y, now, out);
}

}  // namespace touchInput
