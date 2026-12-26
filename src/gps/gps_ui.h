// gps_ui.h — the Cameras page and the GPS status page (LVGL, core 1).
//
// Ordinary SCREENS, loaded by ui::render() like the quad and trend views. They
// must never become lv_layer_top() overlays like the menu: engine alarms live on
// that layer and have to cover these pages.
#pragma once
#include "gps_view.h"

namespace gpsui {
void build();                                                  // once, from ui::begin()
void renderCameras(const GpsView& v, bool night, bool metric);
void renderStatus(const GpsView& v, bool night, bool metric);
}  // namespace gpsui
