// SPDX-License-Identifier: GPL-2.0-only
#include "hdz_gain.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fpv {

double HdzGain::update(double rms) {
  if (skip_) {
    skip_ = false;
    return gain_;
  }
  const double db = 20 * std::log10(std::max(rms, 1e-3));
  if (rms > kClip) return change(db);
  if (rms >= kLow && rms <= kHigh) {
    settled_ = true;
    out_ = 0;
    out_db_ = 0;
    return gain_;
  }
  const int side = rms > kHigh ? 1 : -1;
  if (out_ * side < 0) {  // the other side: a new run
    out_ = 0;
    out_db_ = 0;
  }
  out_ += side;
  out_db_ += db;
  if (settled_ && std::abs(out_) < kWindows) return gain_;
  return change(out_db_ / std::abs(out_));
}

double HdzGain::change(double level_db) {
  out_ = 0;
  out_db_ = 0;
  const double want = 20 * std::log10(kTarget) - level_db;
  const double g = std::clamp(gain_ + std::round(std::clamp(want, -kDown, kUp)), 0.0, max_);
  skip_ = g != gain_;
  return gain_ = g;
}

}  // namespace fpv
