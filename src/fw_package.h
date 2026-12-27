// fw_package.h — a signed firmware file: the plain firmware image followed by an
// 80-byte trailer. Pure C++; host-tested in test/test_fw_package.cpp.
// Made by tools/make_gfw.py in the release workflow.
//
//   u8 signature[72] (ECDSA P-256 over the image, DER, zero-padded), u8 length,
//   u8 0, 0, 0, char "GFW1"
//
// The file arrives in pieces and its length is not known until the end, so the
// last 80 bytes seen are always held back; everything before them is image.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class FwPackage {
 public:
  static constexpr size_t kTrailer = 80;

  // Feed the next piece; write(ctx, data, len) gets the image bytes that are now
  // certain. False if write fails.
  template <class Write>
  bool feed(const uint8_t* d, size_t n, Write write) {
    // Bytes that can go out now: everything held plus new, less one trailer.
    size_t out = held_ + n > kTrailer ? held_ + n - kTrailer : 0;
    const size_t fromHeld = out < held_ ? out : held_;
    if (fromHeld) {
      if (!write(hold_, fromHeld)) return false;
      memmove(hold_, hold_ + fromHeld, held_ - fromHeld);
      held_ -= fromHeld;
      out -= fromHeld;
    }
    if (out && !write(d, out)) return false;
    memcpy(hold_ + held_, d + out, n - out);
    held_ += n - out;
    return true;
  }
  // After the last piece: the signature, or false if this is not a signed package.
  bool signature(const uint8_t*& sig, size_t& len) const {
    if (held_ != kTrailer || memcmp(hold_ + 76, "GFW1", 4) != 0) return false;
    if (hold_[72] < 8 || hold_[72] > 72 || hold_[73] || hold_[74] || hold_[75]) return false;
    sig = hold_;
    len = hold_[72];
    return true;
  }

 private:
  uint8_t hold_[kTrailer];
  size_t held_ = 0;
};
