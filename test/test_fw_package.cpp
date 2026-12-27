// Host tests for src/fw_package.h — splitting a signed firmware file as it arrives.
#include <algorithm>
#include <vector>

#include "gps/check.h"
#include "fw_package.h"

using Bytes = std::vector<uint8_t>;
static Bytes split(const Bytes& f, size_t step, FwPackage& p) {
  Bytes img;
  for (size_t i = 0; i < f.size(); i += step)
    p.feed(f.data() + i, std::min(step, f.size() - i), [&](const uint8_t* d, size_t n) { img.insert(img.end(), d, d + n); return true; });
  return img;
}

int main() {
  Bytes image(5000);
  for (size_t i = 0; i < image.size(); ++i) image[i] = (uint8_t)(i * 7 + i / 256);
  Bytes tail(80, 0);
  for (int i = 0; i < 70; ++i) tail[(size_t)i] = (uint8_t)(200 - i);
  tail[72] = 70;
  memcpy(&tail[76], "GFW1", 4);
  Bytes file = image;
  file.insert(file.end(), tail.begin(), tail.end());

  const uint8_t* sig; size_t len;
  for (size_t step : {1, 3, 79, 80, 81, 1436, 100000}) {
    FwPackage p;
    CHECK(split(file, step, p) == image);
    CHECK(p.signature(sig, len) && len == 70 && !memcmp(sig, tail.data(), 70));
  }
  { FwPackage p; split(image, 1436, p); CHECK(!p.signature(sig, len)); }               // unsigned file
  { FwPackage p; Bytes cut(file.begin(), file.end() - 5); split(cut, 64, p); CHECK(!p.signature(sig, len)); }
  { FwPackage p; Bytes s(tail.begin() + 10, tail.end()); split(s, 64, p); CHECK(!p.signature(sig, len)); }  // too short
  { FwPackage p; CHECK(!p.feed(file.data(), file.size(), [](const uint8_t*, size_t) { return false; })); }
  TEST_MAIN_END();
}
