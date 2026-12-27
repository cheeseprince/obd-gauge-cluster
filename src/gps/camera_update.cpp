// camera_update.cpp — see camera_update.h.
#include "camera_update.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <miniz.h>

#include "../ota_update.h"   // say, joinKnownWifi
#include "camera_db.h"
#include "camera_pack.h"
#include "data_slot.h"
#include "gps_app.h"
#include "gps_map.h"
#include "gps_policy.h"

#ifndef CAMERA_URL
#define CAMERA_URL "https://data.dontgetflocked.com/cameras.geojson.gz"
#endif

namespace {

void* psram(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }

struct Headers { char etag[80] = ""; char date[40] = ""; bool gzip = false; };

esp_err_t onEvent(esp_http_client_event_t* e) {
  if (e->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
  Headers& h = *static_cast<Headers*>(e->user_data);
  if (!strcasecmp(e->header_key, "ETag")) {
    const char* v = e->header_value;
    if (!strncmp(v, "W/", 2)) v += 2;             // "weak" only marks the compressed form
    strlcpy(h.etag, v, sizeof h.etag);
  } else if (!strcasecmp(e->header_key, "Date")) strlcpy(h.date, e->header_value, sizeof h.date);
  else if (!strcasecmp(e->header_key, "Content-Encoding")) h.gzip = strcasestr(e->header_value, "gzip") != nullptr;
  return ESP_OK;
}

// gzip stream -> packer, using the decompressor in the chip's ROM.
class Gunzip {
 public:
  explicit Gunzip(CameraPacker& p) : packer_(p) {
    dict_ = static_cast<uint8_t*>(psram(TINFL_LZ_DICT_SIZE));
    z_ = static_cast<tinfl_decompressor*>(psram(sizeof(tinfl_decompressor)));
    if (z_) tinfl_init(z_);
  }
  ~Gunzip() { free(dict_); free(z_); }
  bool ready() const { return dict_ && z_; }
  bool done() const { return st_ == kDone; }

  bool feed(const uint8_t* d, size_t n) {
    while (n) {
      if (st_ == kBody) {
        size_t in = n, out = TINFL_LZ_DICT_SIZE - pos_;
        const tinfl_status r = tinfl_decompress(z_, d, &in, dict_, dict_ + pos_, &out, TINFL_FLAG_HAS_MORE_INPUT);
        crc_ = esp_rom_crc32_le(crc_, dict_ + pos_, out);
        size_ += out;
        if (out && !packer_.feed(reinterpret_cast<char*>(dict_ + pos_), out)) return false;
        pos_ = (pos_ + out) & (TINFL_LZ_DICT_SIZE - 1);
        d += in; n -= in;
        if (r < 0) return false;
        if (r == TINFL_STATUS_DONE) {
          st_ = kTrailer;
          k_ = 0;
          // The decompressor reads ahead, so it may still hold the first bytes of the
          // trailer. Take them from there, or a good download looks cut short.
          uint32_t held = z_->m_num_bits;
          auto bits = z_->m_bit_buf >> (held & 7);
          for (held >>= 3; held; --held, bits >>= 8) if (!trailer((uint8_t)bits)) return false;
        }
        else if (!in && !out) return false;       // no progress: damaged
        continue;
      }
      const uint8_t b = *d++; n--;
      switch (st_) {
        case kHeader:
          if ((k_ == 0 && b != 0x1F) || (k_ == 1 && b != 0x8B) || (k_ == 2 && b != 8)) return false;
          if (k_ == 3) flags_ = b;
          if (++k_ == 10) next(kExtraLen);
          break;
        case kExtraLen: extra_ |= b << (8 * k_); if (++k_ == 2) { if (extra_) { st_ = kExtra; k_ = 0; } else next(kName); } break;
        case kExtra: if (++k_ == extra_) next(kName); break;
        case kName: if (!b) next(kComment); break;
        case kComment: if (!b) next(kHcrc); break;
        case kHcrc: if (++k_ == 2) st_ = kBody; break;
        case kTrailer: if (!trailer(b)) return false; break;
        default: return false;                    // data after the end
      }
    }
    return true;
  }

 private:
  enum State { kHeader, kExtraLen, kExtra, kName, kComment, kHcrc, kBody, kTrailer, kDone };
  void next(State s) {                            // first optional header part present from s on
    k_ = 0;
    if (s == kExtraLen && !(flags_ & 4)) s = kName;
    if (s == kName && !(flags_ & 8)) s = kComment;
    if (s == kComment && !(flags_ & 16)) s = kHcrc;
    if (s == kHcrc && !(flags_ & 2)) s = kBody;
    st_ = s;
  }
  // CRC-32 and size of the unpacked data.
  bool trailer(uint8_t b) {
    if (st_ != kTrailer) return false;
    tail_[k_] = b;
    if (++k_ < 8) return true;
    uint32_t c, s;
    memcpy(&c, tail_, 4); memcpy(&s, tail_ + 4, 4);
    st_ = kDone;
    return c == crc_ && s == size_;
  }
  CameraPacker& packer_;
  uint8_t* dict_ = nullptr;
  tinfl_decompressor* z_ = nullptr;
  State st_ = kHeader;
  uint8_t flags_ = 0, tail_[8];
  uint32_t k_ = 0, extra_ = 0, crc_ = 0, size_ = 0;
  size_t pos_ = 0;
};

// Sequential writer into a slot, leaving the 16 header bytes blank until commit().
class SlotWriter {
 public:
  // Internal RAM, taken only while an update runs.
  explicit SlotWriter(const esp_partition_t* p)
      : p_(p), buf_(static_cast<uint8_t*>(heap_caps_malloc(kBlock, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))) {
    if (buf_) memset(buf_, 0xFF, kSlotHeader);
  }
  ~SlotWriter() { free(buf_); }
  SlotWriter(const SlotWriter&) = delete;
  SlotWriter& operator=(const SlotWriter&) = delete;
  bool ready() const { return buf_ != nullptr; }
  static bool sink(void* me, const uint8_t* d, size_t n) { return static_cast<SlotWriter*>(me)->add(d, n); }
  bool add(const uint8_t* d, size_t n) {
    crc_ = esp_rom_crc32_le(crc_, d, n);
    len_ += n;
    while (n) {
      const size_t k = min(n, kBlock - fill_);
      memcpy(buf_ + fill_, d, k);
      fill_ += k; d += k; n -= k;
      if (fill_ == kBlock && !flush()) return false;
    }
    return true;
  }
  bool commit(uint32_t version) {
    if (fill_ && !flush()) return false;
    uint8_t h[kSlotHeader];
    memcpy(h, "FKS1", 4);
    memcpy(h + 4, &version, 4); memcpy(h + 8, &len_, 4); memcpy(h + 12, &crc_, 4);
    return esp_partition_write(p_, 0, h, sizeof h) == ESP_OK;
  }
 private:
  bool flush() {
    if (off_ + kBlock > p_->size) return false;
    if (off_ % 65536 == 0 && esp_partition_erase_range(p_, off_, 65536) != ESP_OK) return false;
    memset(buf_ + fill_, 0xFF, kBlock - fill_);
    if (esp_partition_write(p_, off_, buf_, kBlock) != ESP_OK) return false;
    off_ += kBlock;
    fill_ = 0;
    return true;
  }
  static constexpr size_t kBlock = 4096;
  const esp_partition_t* p_;
  uint8_t* buf_;
  size_t fill_ = kSlotHeader;
  uint32_t off_ = 0, len_ = 0, crc_ = 0;
};

// Read the finished slot back the way start-up will.
bool slotGood(const esp_partition_t* p, uint32_t version, uint32_t count) {
  const void* m;
  esp_partition_mmap_handle_t h;
  if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &m, &h) != ESP_OK) return false;
  SlotInfo info;
  CameraDb db;
  const bool ok = parseSlot(static_cast<const uint8_t*>(m), p->size, info) && info.version == version &&
                  db.open(info.payload, info.length) && db.count() == count;
  esp_partition_munmap(h);
  return ok;
}

const char* run(esp_http_client_handle_t http, Headers& hd, void (*pump)(const char*), char* msg, size_t msgLen) {
  Preferences nv;
  nv.begin("cams", false);
  const String known = nv.getString("etag", "");
  if (esp_http_client_open(http, 0) != ESP_OK) return "Camera server\nnot reachable";
  esp_http_client_fetch_headers(http);
  const int code = esp_http_client_get_status_code(http);
  if (code != 200) { snprintf(msg, msgLen, "Camera server\nanswered %d", code); return msg; }
  const int64_t date = parseHttpDate(hd.date);
  if (!date) return "Camera server\nsent no date";
  if (hd.etag[0] && known == hd.etag && gpsApp::cameraCount()) {
    nv.putLong64("checked", date);
    return "Cameras are\nup to date";
  }

  gpsMap::release();                              // the converter needs about 3 MB
  static CameraPacker packer(psram);
  Gunzip gz(packer);
  uint8_t* buf = static_cast<uint8_t*>(malloc(4096));
  if (!packer.ready() || !gz.ready() || !buf) { free(buf); return "Not enough memory"; }
  const uint32_t t0 = millis();
  uint32_t shown = 0, bytes = 0;
  bool ok = true;
  for (int n; ok && (n = esp_http_client_read(http, reinterpret_cast<char*>(buf), 4096)) != 0;) {
    if (n < 0) { ok = false; break; }
    bytes += n;
    ok = hd.gzip ? gz.feed(buf, n) : packer.feed(reinterpret_cast<char*>(buf), n);
    if (millis() - shown > 400) {
      shown = millis();
      snprintf(msg, msgLen, "Updating cameras\n\n%u so far\n\nKeep the power on", (unsigned)packer.count());
      pump(msg);
    }
  }
  free(buf);
  const bool whole = esp_http_client_is_complete_data_received(http) && (!hd.gzip || gz.done());
  Serial.printf("[CAMS] %u bytes (%s) in %u ms, %u cameras, ok=%d whole=%d, heap min %u\n", (unsigned)bytes,
                hd.gzip ? "gzip" : "plain", (unsigned)(millis() - t0), (unsigned)packer.count(), ok, whole,
                (unsigned)ESP.getMinFreeHeap());
  if (!ok || !whole) return "Download failed\n(old list kept)";
  if (!cameraListPlausible(packer.count(), gpsApp::cameraCount())) return "New list looks wrong\n(old list kept)";

  pump("Saving cameras...\n\nKeep the power on");
  const esp_partition_t* slot = gpsApp::spareSlot();
  if (!slot) return "No storage slot";
  const uint32_t t1 = millis(), count = packer.count(), version = max((uint32_t)date, gpsApp::cameraVersion() + 1);
  SlotWriter w(slot);
  if (!w.ready()) return "Not enough memory";
  uint32_t size;
  const bool saved = packer.finish(SlotWriter::sink, &w, size) && w.commit(version) && slotGood(slot, version, count);
  Serial.printf("[CAMS] saved=%d, %u bytes in %u ms\n", saved, (unsigned)size, (unsigned)(millis() - t1));
  if (!saved) return "Saving failed\n(old list kept)";
  nv.putString("etag", hd.etag);
  nv.putLong64("checked", date);
  snprintf(msg, msgLen, "%u cameras\n\nCamera locations: DeFlock volunteers\nand OpenStreetMap contributors (ODbL),\n"
           "via FlockHopper (dontgetflocked.com).", (unsigned)count);
  return msg;
}

}  // namespace

void cameraUpdate(void (*pump)(const char* status)) {
  char ssid[33], msg[192];
  if (!joinKnownWifi(pump, ssid, sizeof ssid)) return;
  pump("Checking cameras...");
  Headers hd;
  esp_http_client_config_t c = {};
  c.url = CAMERA_URL;
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.user_agent = "obd-gauge-cluster";             // says what we are, nothing about whose it is
  c.timeout_ms = 15000;
  c.buffer_size = 4096;
  c.event_handler = onEvent;
  c.user_data = &hd;
  esp_http_client_handle_t http = esp_http_client_init(&c);
  if (!http) { say(pump, "Not enough memory"); return; }
  esp_http_client_set_header(http, "Accept-Encoding", "gzip");
  const char* result = run(http, hd, pump, msg, sizeof msg);
  esp_http_client_cleanup(http);
  say(pump, result);
}
