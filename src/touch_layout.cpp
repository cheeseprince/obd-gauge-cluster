// touch_layout.cpp — see touch_layout.h.
#include "touch_layout.h"

namespace tl {

int rowAt(int x, int y) {
  for (int i = 0; i < kRows; i++) if (row(i).has(x, y)) return i;
  return -1;
}

int cellAt(int x, int y) {
  for (int i = 0; i < 4; i++) if (kCell[i].has(x, y)) return i;
  return -1;
}

}  // namespace tl
