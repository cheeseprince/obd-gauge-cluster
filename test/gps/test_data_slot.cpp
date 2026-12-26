// Host tests for src/gps/data_slot.* — the 16-byte header that wraps cameras.bin in
// a flash data partition: magic "FKS1", u32 version, u32 length, u32 CRC-32.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "check.h"
#include "data_slot.h"

// Build a slot image in memory: header + payload, padded with 0xFF like erased flash.
static std::vector<uint8_t> makeSlot(const std::vector<uint8_t>& payload, uint32_t version, size_t partSize) {
  std::vector<uint8_t> s(partSize, 0xFF);
  const uint32_t len = static_cast<uint32_t>(payload.size());
  const uint32_t crc = crc32(payload.data(), payload.size());
  std::memcpy(s.data(), "FKS1", 4);
  std::memcpy(s.data() + 4, &version, 4);
  std::memcpy(s.data() + 8, &len, 4);
  std::memcpy(s.data() + 12, &crc, 4);
  std::memcpy(s.data() + 16, payload.data(), payload.size());
  return s;
}

int main() {
  {  // crc32 is the standard IEEE CRC-32 (zlib.crc32): check value for "123456789"
    const char* t = "123456789";
    CHECK(crc32(reinterpret_cast<const uint8_t*>(t), 9) == 0xCBF43926u);
    CHECK(crc32(nullptr, 0) == 0u);
  }
  const std::vector<uint8_t> payload = {'F', 'L', 'K', '1', 1, 2, 3, 4, 5, 6, 7, 8};
  {  // a good slot parses and points at the payload
    const auto s = makeSlot(payload, 1797485400, 256);
    SlotInfo info;
    CHECK(parseSlot(s.data(), s.size(), info));
    CHECK(info.version == 1797485400u);
    CHECK(info.length == payload.size());
    CHECK(std::memcmp(info.payload, payload.data(), payload.size()) == 0);
  }
  {  // erased flash (all 0xFF) is not a slot
    std::vector<uint8_t> s(256, 0xFF);
    SlotInfo info;
    CHECK(!parseSlot(s.data(), s.size(), info));
  }
  {  // a corrupted byte (half-written update) fails the CRC
    auto s = makeSlot(payload, 5, 256);
    s[16 + 3] ^= 0x01;
    SlotInfo info;
    CHECK(!parseSlot(s.data(), s.size(), info));
  }
  {  // length larger than the partition is rejected (no read past the end)
    auto s = makeSlot(payload, 5, 256);
    const uint32_t huge = 1u << 30;
    std::memcpy(s.data() + 8, &huge, 4);
    SlotInfo info;
    CHECK(!parseSlot(s.data(), s.size(), info));
    CHECK(!parseSlot(s.data(), 10, info));  // smaller than the header
  }
  {  // chooseSlot: newest valid wins; invalid slots are ignored
    CHECK(chooseSlot(true, 10, true, 20) == 1);
    CHECK(chooseSlot(true, 30, true, 20) == 0);
    CHECK(chooseSlot(false, 99, true, 20) == 1);
    CHECK(chooseSlot(true, 10, false, 99) == 0);
    CHECK(chooseSlot(false, 0, false, 0) == -1);
    CHECK(chooseSlot(true, 7, true, 7) == 0);  // tie: slot A
  }
  {  // cross-language: a slot written by tools/gps/make_slot.py parses here, and its
     // payload is a valid camera file (fixtures/cams_small.slot wraps cams_small.bin)
    std::vector<uint8_t> f;
    if (FILE* fp = std::fopen("fixtures/cams_small.slot", "rb")) {
      int c;
      while ((c = std::fgetc(fp)) != EOF) f.push_back(static_cast<uint8_t>(c));
      std::fclose(fp);
    }
    f.resize(4096, 0xFF);  // as if in a partition: erased flash after the data
    SlotInfo info;
    CHECK(parseSlot(f.data(), f.size(), info));
    CHECK(info.version == 1797485400u);
    CHECK(info.length == 192);  // cams_small.bin
    CHECK(std::memcmp(info.payload, "FLK1", 4) == 0);
  }
  TEST_MAIN_END();
}
