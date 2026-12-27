// camera_update.h — "Update cameras": download the current list over WiFi.
//
// Straight from FlockHopper's public file (dontgetflocked.com/data, ODbL), which
// is converted here as it arrives. The new list goes into the spare slot and its
// header is written last, so lost WiFi or power leaves the old list in use.
// Blocking, on core 1, with OBD and Bluetooth stopped; the caller restarts after.
#pragma once
void cameraUpdate(void (*pump)(const char* status));
