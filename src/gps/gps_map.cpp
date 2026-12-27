// gps_map.cpp — see gps_map.h.
#include "gps_map.h"

#include <Arduino.h>
#include <SD.h>

#include <cmath>
#include <new>

#include "../sd_log.h"
#include "map_font.h"
#include "map_warp.h"

namespace {

constexpr int kImages = 3;                 // one on screen, one newest, one being drawn

void* psram(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }

struct CardIo : MapIo {
  bool read(const char* name, uint32_t off, void* buf, size_t len) override {
    if (logStatus() == LogStatus::NoCard) return false;
    char path[32];
    snprintf(path, sizeof path, "/map/%s", name);
    sdLock();                              // the logger may remount the card; never read across that
    bool ok = false;
    if (SD.exists(path)) {                 // open() on a missing file logs an error every time
      File f = SD.open(path, FILE_READ);
      ok = f && f.seek(off) && f.read((uint8_t*)buf, len) == len;
      if (f) f.close();
    }
    sdUnlock();
    return ok;
  }
};

CardIo g_io;
MapStore* g_store = nullptr;
MapRenderer* g_rend = nullptr;
TaskHandle_t g_task = nullptr;

struct Image { uint16_t* px; MapScene scene; bool has; };
Image g_img[kImages];
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;   // guards everything below
MapScene g_want;
uint32_t g_wantNo = 0, g_doneNo = 0, g_tookMs = 0;
int g_newest = -1, g_shown = -1;

void task(void*) {
  uint32_t epoch = 0, lastForget = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    portENTER_CRITICAL(&g_mux);
    const MapScene s = g_want;
    const uint32_t no = g_wantNo;
    int k = 0;
    while (k == g_newest || k == g_shown) k++;       // three images, at most two taken
    portEXIT_CRITICAL(&g_mux);

    if (sdEpoch() != epoch) { epoch = sdEpoch(); g_store->forget(); }   // card (re)mounted
    const uint32_t t0 = millis();
    const int tiles = g_rend->draw(s, g_img[k].px);
    const uint32_t took = millis() - t0;
    // Nothing found: a card error is remembered as "no map here", so ask again now and then.
    if (!tiles && t0 - lastForget > 30000) { lastForget = t0; g_store->forget(); }

    portENTER_CRITICAL(&g_mux);
    g_img[k].scene = s;
    g_img[k].has = tiles > 0;
    g_newest = k;
    g_doneNo = no;
    g_tookMs = took;
    portEXIT_CRITICAL(&g_mux);
  }
}

}  // namespace

namespace gpsMap {

bool start() {
  for (Image& i : g_img) {
    if (!i.px) i.px = (uint16_t*)psram(MapRenderer::kW * MapRenderer::kH * 2);
    if (!i.px) return false;
  }
  // Never deleted: the map runs until power-off.
  g_store = new (std::nothrow) MapStore(g_io, psram);
  auto* font = new (std::nothrow) LvMapFont(lv_font_montserrat_14);
  if (!g_store || !font) return false;
  g_rend = new (std::nothrow) MapRenderer(*g_store, *font, psram);
  if (!g_rend || !g_rend->ready()) return false;
  // Core 0, so that drawing the next picture and showing this one run side by side.
  // Priority 0: below the knob (2) and OBD (1) tasks there, which always come first.
  if (xTaskCreatePinnedToCore(task, "map", 8192, nullptr, 0, &g_task, 0) != pdPASS) g_task = nullptr;
  return g_task != nullptr;
}

uint32_t request(const MapScene& s) {
  if (!g_task) return 0;
  portENTER_CRITICAL(&g_mux);
  g_want = s;
  const uint32_t no = ++g_wantNo;
  portEXIT_CRITICAL(&g_mux);
  xTaskNotifyGive(g_task);
  return no;
}

uint32_t lastDrawMs() {
  portENTER_CRITICAL(&g_mux);
  const uint32_t t = g_tookMs;
  portEXIT_CRITICAL(&g_mux);
  return t;
}

void release() {
  if (!g_task) return;
  for (int i = 0; i < 100 && !finished(g_wantNo); i++) delay(50);   // let a map in progress finish
  if (finished(g_wantNo)) g_store->release();
}

bool finished(uint32_t number) {
  portENTER_CRITICAL(&g_mux);
  const bool r = (int32_t)(g_doneNo - number) >= 0;
  portEXIT_CRITICAL(&g_mux);
  return r;
}

const uint16_t* image(const MapScene& now, MapScene& drawn) {
  portENTER_CRITICAL(&g_mux);
  g_shown = g_newest;
  const Image i = g_shown >= 0 ? g_img[g_shown] : Image{};
  portEXIT_CRITICAL(&g_mux);
  if (!i.has || i.scene.night != now.night) return nullptr;
  const WarpGap g = warpGap(now, i.scene);
  if (g.px > 260 || g.ratio > 2.6f) return nullptr;   // hardly any of it is on the screen, or a blur
  drawn = i.scene;
  return i.px;
}

}  // namespace gpsMap
