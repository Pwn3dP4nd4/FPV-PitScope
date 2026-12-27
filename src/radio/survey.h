// SPDX-License-Identifier: GPL-2.0-only
// Channel survey (fpv::Radio::survey): what each 156.25 kHz of the band looks like, measured with a fixed gain
// so that every step of the sweep is on the same scale. The chip's own noise floor is not flat across the band
// at a fixed gain (on the RTL8812BU, ~8 dB higher at 5640 than at 5950 MHz), but it changes slowly: each step is
// measured against its own floor, but that floor may rise at most kSlopeDbPerMhz over its neighbours' (passes up
// and down the band). A signal as wide as a whole step (a 40/80/160 MHz WiFi channel) raises that step's floor
// suddenly, so it still shows; it would not if each step were measured against its own floor alone.
//
// Every bin keeps the average and the strongest burst of the last memory() seconds (set_memory), so what changes in
// the band (a WiFi that turns on, a pilot that leaves) shows. A window, not an exponential average: that one lost only
// 4.3 dB per memory(), so a VTX at 50 dB stayed in it ~12 times as long (measured). The burst comes from the same
// window: fading on its own, it ended up under the average of a VTX just switched off. Seconds, not sweeps: how long
// a sweep takes depends on the band, the pilots checked and the receiver.
#pragma once
#include <array>
#include <complex>
#include <map>
#include <vector>

namespace fpv {

using cfs = std::complex<float>;

struct SurveyBin {
  double mhz = 0;      // centre of the bin
  float mean_db = 0;   // average power, dB over the floor
  float last_peak_db = 0;  // strongest 0.1 ms slice in the last pass alone, dB over the floor (the waterfall: bursts
                           // show, and nothing lingers as in peak_db)
  float peak_db = 0;   // strongest 0.1 ms slice of the last memory() seconds, dB over the floor
  float duty = 0;      // fraction of 0.1 ms slices more than 6 dB over the floor
  unsigned seq = 0;    // SurveyGrid::merges() when this bin was last measured (which part of the band is fresh)
  float last_mean_db = 0;  // average power of the last pass alone, dB over the floor: what is there now
};

// One step of the sweep, measured outside any lock (survey_measure), merged into the grid later
struct SurveyStep {
  double centre_hz = 0;
  double floor = 0;  // 10th percentile of the step's bins (linear, FFT units)
  float clip = 0;    // fraction of samples at the ADC's full scale (a strong signal close by: the gain is too high)
  float peak_abs = 0;  // largest |I| or |Q|, as a fraction of full scale
  struct Bin {
    long index;      // in the grid
    double mean;     // linear, FFT units
    double peak;
    float duty;
  };
  std::vector<Bin> bins;
};

// Values measured at a gain g dB below the survey's: power x 10^(g/10), so every step is on the same scale
void survey_scale(SurveyStep &s, double db);

class SurveyGrid {
 public:
  static constexpr double kLo = 5300e6, kBin = 40e6 / 256;
  static constexpr int kBins = 4480;                    // 5300..6000 MHz
  static constexpr double kMemoryS = 60;                // default seconds in the sliding average
  static constexpr double kDutyOver = 4;                // 6 dB over the floor counts as "on"
  static constexpr double kSlopeDbPerMhz = 0.065;       // the chip's floor changes at most this (measured ~0.026)
  static constexpr double kFloorWeight = 0.25;          // sliding average of each step's floor

  // lo_hz/bins: the band the grid holds (default 5300..6000 MHz); another band (2.4 GHz) passes its own
  void reset(double lo_hz = kLo, int bins = kBins);
  double lo_hz() const { return _lo; }
  void set_memory(double seconds) { _memory = seconds < 1 ? 1 : seconds; }
  double memory() const { return _memory; }
  // Floor to judge levels by at a step (the step's own, capped by its neighbours'), 0 = not seen yet
  double reference(double centre_hz) const;
  // t_s: when it was measured, on any clock that does not go back until reset()
  void merge(const SurveyStep &s, double t_s);
  void end_sweep() { _sweeps++; }
  int sweeps() const { return _sweeps; }
  // Steps merged so far (grows by one each merge): a bin's SurveyBin::seq says how recently it was measured
  unsigned merges() const { return _merges; }
  std::vector<SurveyBin> spectrum() const;
  // The band's noise floor: median of the steps' floors, dB in FFT units at the survey's gain (0 = no step yet). It
  // rises on every channel when something overloads the receiver (a radio at high power next to it). Steps in
  // gain_khz (step centre in kHz -> dB) measured under nominal_db are left out: scaled back up, the chip's own
  // noise at less gain reads higher than it is.
  double floor_db(const std::map<long, double> &gain_khz = {}, double nominal_db = 0) const;

 private:
  // The window, in slices of memory() / kSlices: one is dropped whole once its start is memory() old
  static constexpr int kSlices = 10;
  struct Slice {
    double start = 0;           // when its first measurement was taken (s)
    double mean = 0, duty = 0;  // sums of its n measurements
    double peak = 0;            // the strongest of them
    int n = 0;                  // 0: empty
  };
  struct Acc {
    std::array<Slice, kSlices> slices;
    int slice = 0;  // the one being filled
    double mean = 0, peak = 0, duty = 0;  // over the window
    double last_peak = 0, last_mean = 0;  // of the last merge alone
    bool seen = false;  // measured at least once
    long step = 0;  // the step that last saw it (kHz)
    unsigned seq = 0;  // _merges when it was last updated
  };
  void update_refs();
  void average(Acc &a, const SurveyStep::Bin &b, double t_s) const;  // b into the window
  std::vector<Acc> _acc;
  std::map<long, double> _step_floor;  // by step centre (kHz)
  std::map<long, double> _step_ref;    // _step_floor capped by the neighbours (update_refs)
  int _sweeps = 0;
  unsigned _merges = 0;
  double _memory = kMemoryS;
  double _lo = kLo;
  int _bins = kBins;
};

// One capture: 0.1 ms slices (16 FFTs of 256, Hann). Only bins in [-reach_hz, +reach_hz) of the centre go into
// the step: with steps 2 x reach apart, every frequency is measured once a sweep (overlapping steps would count
// some twice and mix in the filter's edges); bins within 0.3 MHz of DC (the chip's LO leak) are left out.
// floor_hint: SurveyGrid::reference(), in this capture's units (0 = use this step's own floor for duty).
// full_scale: the ADC's (12 bits: 2048), for clip and peak_abs.
SurveyStep survey_measure(const cfs *x, size_t n, double centre_hz, double fs, double reach_hz, double floor_hint,
                          float full_scale = 2048);
// The same, measuring [from_hz, to_hz) of the centre (from_hz < 0 < to_hz; at most +-fs/2), into a grid starting at
// grid_lo_hz (SurveyGrid::lo_hz): the 2.4 GHz survey's end steps reach further out to cover the band's edges
SurveyStep survey_measure(const cfs *x, size_t n, double centre_hz, double fs, double from_hz, double to_hz,
                          double grid_lo_hz, double floor_hint, float full_scale = 2048);

}  // namespace fpv
