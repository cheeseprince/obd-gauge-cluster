// data_slot.h — the header that wraps a data file (cameras.bin) in a flash data
// partition, so the camera list can be updated without a new firmware.
// Pure C++; host-tested in test/gps/test_data_slot.cpp. Written by tools/gps/make_slot.py.
//
// Layout (little-endian):  char magic[4] = "FKS1", u32 version (Unix time the
// data was downloaded), u32 length (payload bytes), u32 CRC-32 of the payload,
// then the payload. Two partitions (cams0, cams1) hold one slot each; the
// device uses the newest slot whose CRC checks out, so a half-written update
// is simply ignored.
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr size_t kSlotHeader = 16;

struct SlotInfo {
  uint32_t version = 0;
  uint32_t length = 0;
  const uint8_t* payload = nullptr;
};

// Standard IEEE CRC-32 (same as Python's zlib.crc32).
uint32_t crc32(const uint8_t* data, size_t len);

// Validate a slot occupying `size` bytes of flash. True and fills `info` if the
// magic, length and CRC all check out.
bool parseSlot(const uint8_t* part, size_t size, SlotInfo& info);

// Which slot to use: 0 (A), 1 (B) or -1 (none). Newest valid wins; a tie goes to A.
int chooseSlot(bool aValid, uint32_t aVersion, bool bValid, uint32_t bVersion);
