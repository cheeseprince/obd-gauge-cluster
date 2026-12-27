// gps_map.h — street map from the SD card (/map/*.FKM), drawn in the background.
//
// The map has its own task, below loop() in priority, and draws into its own
// images. However slow the card or a dense city is, the knob, gauges and engine
// alarms never wait for it. Before start(), or with no map file here, image() is nullptr.
#pragma once
#include "map_render.h"

namespace gpsMap {
// Take the memory (about 2 MB of PSRAM, an 8 KB task stack) and start the task. Called
// once a GPS has been seen and the card has a map, so nobody else pays for it.
bool start();                              // false = not enough memory
uint32_t request(const MapScene& s);       // draw this next (replaces a waiting request); returns its number
bool finished(uint32_t number);            // that request (or a later one) has been drawn
uint32_t lastDrawMs();                     // how long the latest one took
void release();                            // give the tile memory back; call only when no more requests will follow
// Core 1: the newest picture (MapRenderer::kW x kH) if `now` can still be made from
// it, else nullptr. It stays untouched until the next call. `drawn` is the scene it
// shows: use warpFor(now, drawn, ...) to put it on the screen.
const uint16_t* image(const MapScene& now, MapScene& drawn);
}  // namespace gpsMap
