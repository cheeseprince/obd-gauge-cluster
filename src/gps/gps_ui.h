// gps_ui.h — the GPS status page (LVGL, core 1).
//
// An ordinary SCREEN, loaded by ui::render() like the quad and trend views. It
// must never become an lv_layer_top() overlay like the menu: engine alarms live
// on that layer and have to cover this page.
#pragma once
#include "gps_view.h"

namespace gpsui {
void build();                                                  // once, from ui::begin()
void renderStatus(const GpsView& v, bool night, bool metric);
}  // namespace gpsui
