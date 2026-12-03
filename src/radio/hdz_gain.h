// SPDX-License-Identifier: GPL-2.0-only
// fpv::HdzGain: the gain while watching HDZero, from the level (rms, 12-bit ADC units) of each ~100 ms of samples.
//
// Replaces kepyur's kp::GainControl (native/radio/rules.h: target 150, band 85-260, a change on any window out of it).
// MEASURED (2026-12-02, 8812BU, VTX on R1 at 25 mW and ~3 m, docs/research/prueba-hdzero "Medida D"):
//   - the level of a still VTX moves by itself: 51 -> 169 over a minute at a fixed 22 dB, with one-window drops of
//     ~6 dB. kp::GainControl answered each drop with +6 dB and the next window with -6: 44 changes in 60 s, mostly in
//     pairs, and each change costs frames (2.2-4.1 lost a second against ~1.4 without changes).
//   - a live gain change gives the dB asked (+6 dB moved the level 3.6 / 7.0 / 6.1 dB): the chip is not the cause.
//   - more level, better picture: evm -20 to -22 dB at 150-260, -23 dB at 290-370; below 70, 8 frames lost a second.
//     kepyur's README (native/dsp/hdz, "Gain") has the receiver's peaks near 1100 of its 1250-1500 limit at rms 411,
//     and no picture at 810: the band stops well short of that.
// So: aim higher, and change only when the level stays out of the band (kWindows in a row, same side), except when it
// nears overload. Until the level first reaches the band (a new watch) every window counts, as kepyur's did.
#pragma once

namespace fpv {

class HdzGain {
 public:
  static constexpr double kTarget = 250, kLow = 150, kHigh = 400;  // rms
  static constexpr double kClip = 500;  // above this, lower at once: the peaks near the receiver's limit
  static constexpr int kWindows = 3;    // ~300 ms out of the band, on the same side, before a change
  static constexpr double kUp = 6, kDown = 18;  // dB per change at most

  HdzGain(double gain_db, double max_db) : gain_(gain_db), max_(max_db) {}
  double update(double rms);  // one window of samples; returns the gain to use from now on
  double gain() const { return gain_; }

 private:
  double change(double level_db);

  double gain_, max_;
  bool settled_ = false;  // the level has been in the band since the start
  bool skip_ = false;     // the window after a change mixes both gains
  int out_ = 0;           // windows in a row out of the band: > 0 above, < 0 below
  double out_db_ = 0;     // their levels (dB), summed
};

}  // namespace fpv
