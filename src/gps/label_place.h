// label_place.h — put distance labels on a 480x320 screen without overlaps.
// Pure C++; host-tested in test/gps/test_label_place.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct LabelRect { int16_t x, y, w, h; };

// `want` is the preferred box; it is first pulled fully on screen. If it
// overlaps a placed box it moves in 8 px steps across the arrow, then back along
// (slideDx, slideDy), the unit vector towards the truck, then up or down.
// False if no free spot is found: skip the label, still draw the arrow.
bool placeLabel(LabelRect want, float slideDx, float slideDy, const LabelRect* placed, size_t n,
                LabelRect& out);
