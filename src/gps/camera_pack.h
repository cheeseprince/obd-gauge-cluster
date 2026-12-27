// camera_pack.h — turn FlockHopper's camera GeoJSON into our FLK2 camera file, as
// it downloads. Pure C++; host-tested in test/gps/test_camera_pack.cpp against
// tools/gps/pack_cameras.py, which must give byte-identical output.
//
// The source is 40 MB, so it is never held in memory: feed() takes it in pieces of
// any size and keeps 12 bytes per camera. finish() sorts and writes the file.
#pragma once
#include <stddef.h>
#include <stdint.h>

class CameraPacker {
 public:
  static constexpr uint32_t kMaxCameras = 220000, kMaxMulti = 40000;
  using Alloc = void* (*)(size_t);                       // PSRAM on the device
  using Sink = bool (*)(void* ctx, const uint8_t* data, size_t len);

  explicit CameraPacker(Alloc alloc);
  bool ready() const { return recs_ && multi_ && names_; }

  // False once the input is not usable (not JSON, too many cameras or brands).
  bool feed(const char* data, size_t len);
  uint32_t count() const { return n_; }

  // After the last piece. False if the document was incomplete or a write failed.
  // `size` = bytes handed to the sink.
  bool finish(Sink sink, void* ctx, uint32_t& size);

 private:
  struct Rec { int32_t lat, lon; uint16_t multi; uint8_t brand, dir; };
  enum class St : uint8_t { Value, String, Escape, Unicode, Bare };
  enum Key : uint8_t { kOther, kFeatures, kGeometry, kType, kCoordinates, kProperties, kBrand, kDirection,
                       kDirections, kCardinal };
  static constexpr int kMaxDepth = 12;
  struct Level { bool array; Key key; uint16_t index; };  // key = the member this container is the value of

  bool open(bool array);
  bool close(bool array);
  void scalar(bool isString);
  void put(char c) { if (len_ < sizeof buf_ - 1) buf_[len_++] = c; else long_ = true; }
  bool endFeature();
  static uint32_t cell(const Rec& r);

  Rec* recs_ = nullptr;
  uint8_t (*multi_)[8] = nullptr;
  char (*names_)[64] = nullptr;       // brand names in order of appearance
  uint32_t n_ = 0, nMulti_ = 0, nNames_ = 0;

  // tokenizer
  St st_ = St::Value;
  Level lv_[kMaxDepth];
  int depth_ = 0;
  bool bad_ = false, done_ = false, wantKey_ = false, isKey_ = false, long_ = false;
  Key key_ = kOther;
  char buf_[128];
  size_t len_ = 0;
  uint32_t uni_ = 0, hi_ = 0;
  int uniN_ = 0;

  // the feature being read
  bool point_ = false, hasDir_ = false, north_ = false;
  double xy_[2] = {0, 0}, dir_ = 0;
  int nXy_ = 0, nDirs_ = 0;
  uint8_t dirs_[8];
  char brand_[64];
};
