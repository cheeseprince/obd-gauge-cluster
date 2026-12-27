// auto_zoom.cpp — see auto_zoom.h.
#include "auto_zoom.h"

#include <algorithm>

double AutoZoom::target(const CameraHit* hits, size_t n, double rangeM) {
  double fit = rangeM;
  if (n) {
    const double group = hits[0].distM * kSimilar + kSimilarM;
    fit = hits[0].distM;
    for (size_t i = 1; i < n && hits[i].distM <= group; ++i) fit = hits[i].distM;  // nearest first
  }
  return std::max(kMinMPerPx, fit / kFitPx);
}

double AutoZoom::update(const CameraHit* hits, size_t n, double rangeM) {
  const double want = target(hits, n, rangeM);
  if (cur_ <= 0) cur_ = want;
  else if (want > cur_ * kDeadband) cur_ = std::min(want, cur_ * kOutStep);
  else if (want < cur_ / kDeadband) cur_ = std::max(want, cur_ / kInStep);
  return cur_;
}
