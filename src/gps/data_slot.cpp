// data_slot.cpp — see data_slot.h.
#include "data_slot.h"

#include <cstring>

namespace {
// Reflected polynomial 0xEDB88320. Computed by the compiler, so it takes no RAM.
struct CrcTable {
  uint32_t v[256];
  constexpr CrcTable() : v() {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      v[i] = c;
    }
  }
};
constexpr CrcTable kCrc;
}  // namespace

uint32_t crc32(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) crc = kCrc.v[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

bool parseSlot(const uint8_t* part, size_t size, SlotInfo& info) {
  if (!part || size < kSlotHeader || std::memcmp(part, "FKS1", 4) != 0) return false;
  uint32_t version, length, crc;
  std::memcpy(&version, part + 4, 4);
  std::memcpy(&length, part + 8, 4);
  std::memcpy(&crc, part + 12, 4);
  if (length == 0 || length > size - kSlotHeader) return false;
  if (crc32(part + kSlotHeader, length) != crc) return false;
  info.version = version;
  info.length = length;
  info.payload = part + kSlotHeader;
  return true;
}

int chooseSlot(bool aValid, uint32_t aVersion, bool bValid, uint32_t bVersion) {
  if (aValid && bValid) return bVersion > aVersion ? 1 : 0;
  if (aValid) return 0;
  if (bValid) return 1;
  return -1;
}
