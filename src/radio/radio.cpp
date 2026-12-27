// SPDX-License-Identifier: GPL-2.0-only
// fpv::Radio: one RTL8812BU (wifi-sdr Receiver) + a DSP thread for FPV-PitScope.
// Derived from kepyur's native/radio/radio.cpp (https://github.com/gilankpam/kepyur, GPL-2.0), with this app's
// additions as plain code: scan plans (set_scan_plan), how the picture is drawn (set_picture), digital signals in the
// scan (set_digital_scan, src/kp_ext/digital_scan.cpp) and stream gaps in IQ recordings. The video
// decoders are fpvDROID's native/dsp (https://github.com/Auburn/fpvDROID, GPL-2.0).
#include "radio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "log.h"
#include "receiver.h"
#include "spectrum.h"
#include "stream88xx.h"
#include "digital_scan.h"  // src/kp_ext
#include "hdz_gain.h"
#include "hdz_watch.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace fpv {

using namespace kp;  // fpvDROID native/dsp: FrontEnd, Psd, find_humps, check_video, nearest_channel...

int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

namespace {
constexpr double kFs = 40e6;
constexpr double kEdge = 16.5e6;     // usable +- span at 40 MS/s (BW40 DFIR is flat to ~17 MHz)
constexpr double kStep = 20e6;       // a hump up to ~13 MHz wide is fully inside some step's span
constexpr double kCapture = 0.09;    // s of IQ per scan step (60 ms acquisition + ~300 lines)
// With pictures (set_survey_shots) the capture is longer: a field comes out at the field start after it, so after
// the acquisition the decoder waits up to a field for a field start and then needs a whole one: 60 + 20 + 20 ms for
// PAL, with some to spare. Measured in radio_sim, NTSC FM in R4: a picture in 1 check of 2 with kCapture, in 2 of 2
// with this. The sync check still reads only kCapture of it. ~44 % more contiguous banks: a step whose longer
// capture is cut after kCapture (the stream restarts or skips a bank) is taken again with kCapture and no picture,
// so a link that only just carries kCapture does not skip it
constexpr double kShotCapture = 0.13;
constexpr double kPsdSpan = 0.012;   // s of it for the spectrum
constexpr int kSettleBanks = 40;     // ~8 ms after a retune (chip AGC)
// A scan step needs ~550 contiguous banks (settle, spectrum, kCapture; ~790 with kShotCapture). A link that cannot
// carry 40 MS/s never gets there and every restart starts the step over: after this many restarts in one step it is
// skipped. Measured (8812BU on AMD 1022:43D5): the stream fails before bank ~200 every time, 89 restarts in 30 s and
// no sweep.
constexpr int kStepRestarts = 3;
// A watch at 40 MS/s that restarts this often falls back to 20 MS/s (same picture: the BW20 RX filter is
// +-10 MHz either way). A link that cannot carry 40 MS/s restarts every 0.2-0.3 s (Chrome's WebUSB: ~14k
// transfers/s against the 24.4k needed); a healthy one runs minutes without one.
constexpr int64_t kSnrEveryMs = 500;  // live SNR while watching (~2 % of a core at 20 MS/s)
constexpr double kSnrSpan = 8e6;      // +- span the BW20 RX filter passes flat (-3 dB at ~9.2 MHz)
// How far the video is above the tuned frequency: the middle of the FM swing, sync tip to white, from the sync
// levels (white is 2.5 sync depths over blanking). Measured on synthetic NTSC and PAL, while firmly locked: within
// 0.2 MHz; on real ones, well tuned, -0.6 to +1.6 MHz. Not from stats older than kStatsFreshMs (they are taken
// once a second): the stream has stalled.
constexpr double kSwingMiddle = 1.75;  // in sync depths above the tip
constexpr int64_t kStatsFreshMs = 2500;
constexpr int kFallbackFaults = 3;
// HDZero: the gain follows the level (HdzGain) in ~100 ms windows, from 12 dB (kepyur native/dsp/hdz/README.md "Gain": a weak signal at
// 12 dB sits deeper in the ADC's noise than it has to, 29 dB overloads a VTX 3 m away)
constexpr int kHdzGainBanks = 488;
constexpr double kHdzStartGainDb = 12;
// survey: fixed gain, so every step is on the same scale (src/radio/survey.h). High enough for a far WiFi to
// stand over the chip's noise, low enough that a VTX a few metres away does not clip.
constexpr double kSurveyGainDb = 30;
// survey: a step whose samples clip (more than this fraction at full scale) is measured again with less gain
constexpr float kSurveyClipMax = 1e-4f;
constexpr double kSurveyGainStepDown = 10, kSurveyGainStepUp = 5, kSurveyGainMin = 0;
// ... and gets its gain back when its loudest sample is under this fraction of full scale (18 dB of headroom)
constexpr float kSurveyRaiseUnder = 0.12f;
// survey: each step measures [-reach, +reach) of its centre; src/scan_plan.cpp puts steps 2 x reach apart
constexpr double kSurveyReach = 10e6;
// survey of a band (survey(lo, hi)): the first and last steps measure out to the band's edges, at most this far from
// their centre (the 40 MHz RX filter passes +-20 MHz; src/scan_plan.cpp keeps 2.4 GHz centres in 2422..2462)
constexpr double kSurveyEdgeReach = 20e6;
// survey: a pilot not seen for this many sweeps has left
constexpr int kSurveyLostSweeps = 3;
// survey: an analog pilot this close to a stronger one is its sideband copy (see scan_step_done)
constexpr double kSurveySidebandMhz = 15;
// survey: a hump already checked for video is not checked again (streaming, ~100 ms) for this many sweeps
constexpr int kSurveyRecheckSweeps = 5;
constexpr int64_t kFallbackWindowMs = 5000;
// scan: a signal cut by a step's edge gets a step of its own (see add_cut_steps), centred so that this much on
// each side of where it was seen fits (find_humps takes humps up to 24 MHz wide)
constexpr double kCutReach = 12e6;
constexpr float kCutMinSnrDb = 10;  // weaker cut signals are left alone (a wide WiFi's skirts, noise)
constexpr double kSameStep = 1e6;   // two extra steps this close are the same one
constexpr size_t kMaxCutSteps = 8;  // per scan: a band full of WiFi does not double the scan time

// Raise this thread's priority (the USB stream thread must never miss a chip deadline; the DSP thread
// must keep up). Best effort: logs what the OS allowed.
void boost_thread(const char *what) {
#ifdef _WIN32
  const int tid = static_cast<int>(GetCurrentThreadId());
  const int rc = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST) ? 0 : -1;  // ~ nice -10
#else
  const int tid = static_cast<int>(gettid());
  const int rc = setpriority(PRIO_PROCESS, tid, -10);
#endif
  KP_LOGI("radio: %s thread %d nice -10: %s", what, tid, rc == 0 ? "ok" : "refused");
}

std::vector<double> scan_plan() {
  std::vector<double> p;
  // the common analog bands first (A, B, E, F, R: 5645..5945), then the low band (L: 5362..5621)
  for (double c = 5652e6; c <= 5940e6; c += kStep) p.push_back(c);
  for (double c = 5370e6; c <= 5630e6; c += kStep) p.push_back(c);
  return p;
}

// The last field the video decoder gets from a sync check's capture (kShotCapture); none if it never locks. A
// second decode of the same samples: check_video keeps no picture.
SurveyShot take_shot(const cf *x, size_t n, double fs, double offset_hz) {
  SurveyShot s;
  FrontEnd fe(fs, offset_hz, [&](const Frame &f) {
    s.width = f.width;
    s.height = f.height;
    s.rgbx.assign(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4);
  });
  fe.feed(x, n);
  return s;
}

// Banks that did not arrive whole and on time, and packets handed on as zeros. The newer wifi-sdr of the browser build
// (web/radio) drops such a bank whole and counts only that (drops).
template <class S> uint64_t late_banks(const S &s) {
  if constexpr (requires { s.late_banks; }) return s.late_banks;
  else return s.drops;
}
template <class S> uint64_t missing_packets(const S &s) {
  if constexpr (requires { s.missing_packets; }) return s.missing_packets;
  else return 0;
}

// A picture is coming: most lines find their hsync, or the signal is weak and the decoder holds its grid by the
// fold of the lines (holding; lock_recent is then the few lines that still find theirs). As kepyur's radio.
bool locked(const DecoderStats &s) { return !s.acquiring && (s.lock_recent > 0.5f || s.holding); }

// How far over the floor the spectrum gets within +-half_hz of offset_hz, measured as find_humps measures a hump
// (median over ~0.6 MHz, floor the lower quartile): a pinned pilot's level when it no longer makes a hump
float level_at(const std::vector<float> &db, double offset_hz, double half_hz) {
  const int n = static_cast<int>(db.size());
  const double bin = kFs / n;
  const int hw = std::max(2, static_cast<int>(0.3e6 / bin));
  auto median = [&](int i) {
    std::vector<float> win(db.begin() + std::max(0, i - hw), db.begin() + std::min(n, i + hw + 1));
    std::nth_element(win.begin(), win.begin() + win.size() / 2, win.end());
    return win[win.size() / 2];
  };
  std::vector<float> sm(n);
  for (int i = 0; i < n; i++) sm[i] = median(i);
  float pk = -1e9f;
  for (int i = 0; i < n; i++)
    if (std::fabs((i - n / 2) * bin - offset_hz) <= half_hz) pk = std::max(pk, sm[i]);
  std::nth_element(sm.begin(), sm.begin() + n / 4, sm.end());
  return pk - sm[n / 4];
}
}  // namespace

Radio::Radio(FrameSink frames) : _frames(std::move(frames)) {}

Radio::~Radio() { close(); }

bool Radio::is_open() const {
  std::lock_guard<std::mutex> l(_m);
  return _open;
}

bool Radio::superspeed() const {
  std::lock_guard<std::mutex> l(_m);
  return _superspeed;
}

void Radio::open(int fd) {
  close();
  auto log = std::make_shared<Logger>();
  auto rx = std::make_unique<wsdr::Receiver>(log);
  wsdr::RxSettings s;
  s.freq = 5769e6;
  {
    std::lock_guard<std::mutex> l(_m);
    s.rate_sel = _max_rate;
  }
  s.wide = true;
  s.agc = true;
  KP_LOGI("radio: opening adapter (%s)", fd >= 0 ? "Android fd" : "bus scan");
  rx->open(wsdr::kPid8812bu, s, -1, {}, fd);
  const auto caps = rx->caps();
  KP_LOGI("radio: %s, USB %s, fastest continuous rate %.1f MS/s", caps.chip.c_str(), caps.superspeed ? "3" : "2",
          wsdr::Receiver::rate_of(caps.min_rate_sel) / 1e6);
  if (!caps.superspeed) {
    // 40 MS/s does not stream on USB 2; open at a rate it can, so the stream still comes up for diagnostics
    s.rate_sel = caps.min_rate_sel;
    rx->set(s);
  }
  {
    std::lock_guard<std::mutex> l(_m);
    _superspeed = caps.superspeed;
    _chip = caps.chip;
    _open = true;
    set_mode(Mode::Idle);
    _req_hz = s.freq;
    _req_rate = s.rate_sel;
    _fallback = false;
  }
  _banks = 0;
  _dropped = 0;
  _stop = false;
  _rx = std::move(rx);
  _ddropped = 0;
  _hdz = std::make_unique<HdzWatch>(_frames, _osd);
  _dsp = std::thread([this] { dsp_loop(); });
  _decoder = std::thread([this] { decode_loop(); });
  _rx->start([this](const uint8_t *b, size_t n, const wsdr::BankMeta &m) {
    on_bank(b, n, m.seq, m.gen, m.fs, m.centre_hz, m.shift_hz, m.gapped);
  });
}

void Radio::close() {
  _stop = true;
  _qcv.notify_all();
  if (_rx) _rx->stop();
  if (_dsp.joinable()) _dsp.join();
  _dqcv.notify_all();
  if (_decoder.joinable()) _decoder.join();
  _hdz.reset();  // no thread feeds it any more
  abort_record("closed");  // the DSP thread is gone: its recording state is ours now
  {
    std::lock_guard<std::mutex> l(_dqm);
    _dq.clear();
  }
  _fe.reset();
  if (_rx) {
    _rx->close();
    _rx.reset();
    KP_LOGI("radio: closed");
  }
  std::lock_guard<std::mutex> l(_m);
  _open = false;
  _mode = Mode::Idle;
  std::lock_guard<std::mutex> q(_qm);
  _q.clear();
}

// Receiver stream thread: copy only.
void Radio::on_bank(const uint8_t *b, size_t n, uint64_t seq, uint32_t gen, double fs, double centre, double shift,
                    bool gapped) {
  thread_local bool boosted = false;
  if (!boosted) {
    boosted = true;
    boost_thread("usb stream");
  }
  std::vector<uint8_t> v;
  {
    std::lock_guard<std::mutex> l(_qm);
    if (!_pool.empty()) {
      v = std::move(_pool.back());
      _pool.pop_back();
    }
  }
  v.assign(b, b + n);
  {
    std::lock_guard<std::mutex> l(_qm);
    if (_q.size() >= _qcap) {
      _pool.push_back(std::move(_q.front().data));
      _q.pop_front();
      _dropped++;
    }
    _q.push_back(Bank{std::move(v), seq, gen, fs, centre, shift, gapped});
  }
  _banks++;
  _qcv.notify_one();
}

void Radio::tune(double hz, int rate_sel, bool hdzero) {
  wsdr::RxSettings s = _rx->settings();
  s.freq = hz;
  s.rate_sel = rate_sel;
  s.wide = true;
  if (hdzero) {  // never the chip's AGC (kepyur): the fixed gain chosen, or HdzGain's
    std::lock_guard<std::mutex> l(_m);
    s.scan_step = false;
    s.allow_gapped = false;
    s.agc = false;
    s.gain_db = _hdz_gc ? _hdz_gc->gain() : std::max(_gain_db, 0.0);
    _hdz_gain_db = s.gain_db;
  } else {
    std::lock_guard<std::mutex> l(_m);
    // a scan retunes nonstop: at once, with the chip's fast hop (cmake/kepyur_patches.cmake, set "scanstep"). A watch
    // keeps the receiver's wait for more settings
    s.scan_step = _mode == Mode::Scan;
    // survey: fixed gain for the spectrum; the candidate check (_pass) with the usual gain (AGC): a VTX
    // close by clips at the survey's fixed gain and its video never locks (measured: lock 0.08 vs 0.96)
    const bool gapped = gapped_pass();
    const double g = gapped ? survey_gain(hz) : _gain_db;
    // survey: one bank at a time (cmake/kepyur_patches.cmake, set "gapped"): it needs no contiguous samples
    // and the chip then never misses a deadline while it retunes nonstop
    s.allow_gapped = gapped;
    s.agc = g < 0;
    if (g >= 0) s.gain_db = g;
  }
  _rx->set(s);
  std::lock_guard<std::mutex> l(_m);
  _req_hz = hz;
  _req_rate = rate_sel;
}

bool Radio::gapped_pass() const {
  // a scan too when the link does not carry 40 MS/s (set_max_rate): contiguous, no step with a candidate was finished
  return _mode == Mode::Scan && (_survey || _max_rate != 1) && _pass == SurveyPass::Gapped;
}

void Radio::set_mode(Mode m) {
  _mode = m;
  _mode_epoch++;
  // of the watch before: until the first ones of the new one came, the status said it was locked (with its fps)
  _vstats = DecoderStats{};
  _fps = 0;
}

void Radio::scan(double prefer_hz) {
  std::lock_guard<std::mutex> l(_m);
  _survey = false;
  _survey_gain.clear();
  _resume_hz = prefer_hz > 0 ? prefer_hz : _mode == Mode::Watch ? _watch_hz : 0;
  // what it goes back to when it finds nothing keeps its kind; another channel has none yet
  if (_mode != Mode::Watch || _resume_hz != _watch_hz) _watch_kind = VideoKind::Analog;
  set_mode(Mode::Scan);
}

void Radio::survey(double lo_hz, double hi_hz, bool spectrum_only) {
  std::lock_guard<std::mutex> l(_m);
  _survey = true;
  _survey_spectrum_only = spectrum_only;
  _survey_lo = lo_hz;
  _survey_hi = hi_hz;
  _resume_hz = 0;
  {
    const double m = _grid.memory();
    // a band outside the default grid (5300..6000 MHz) gets a grid of its own, with kSurveyEdgeReach to spare
    if (hi_hz > lo_hz && (lo_hz < SurveyGrid::kLo || hi_hz > SurveyGrid::kLo + SurveyGrid::kBins * SurveyGrid::kBin)) {
      const double glo = std::floor((lo_hz - kSurveyEdgeReach) / 1e6) * 1e6;
      _grid.reset(glo, static_cast<int>(std::ceil((hi_hz - glo + kSurveyEdgeReach) / SurveyGrid::kBin)));
    } else {
      _grid.reset();
    }
    _grid.set_memory(m);
  }
  _sweep_start_ms = now_ms();
  _sweep_ms = 0;
  _survey_gain.clear();
  _survey_known.clear();
  _pilots.clear();
  _shots.clear();
  set_mode(Mode::Scan);
}

double Radio::survey_gain(double hz) const {
  const auto it = _survey_gain.find(std::lround(hz / 1e3));
  return it == _survey_gain.end() ? kSurveyGainDb : it->second;
}

void Radio::set_survey_memory(double seconds) {
  std::lock_guard<std::mutex> l(_m);
  _grid.set_memory(seconds);
}

std::vector<SurveyBin> Radio::survey_spectrum(int *sweeps) {
  std::lock_guard<std::mutex> l(_m);
  if (sweeps) *sweeps = _grid.sweeps();
  return _grid.spectrum();
}

Radio::SurveyHealth Radio::survey_health() const {
  std::lock_guard<std::mutex> l(_m);
  SurveyHealth h;
  h.floor_db = _grid.floor_db(_survey_gain, kSurveyGainDb);
  for (const auto &[key, gain] : _survey_gain)
    if (gain < kSurveyGainDb) h.clipping_mhz.push_back(key / 1e3);
  return h;
}

void Radio::watch(double hz, VideoKind kind) {
  std::lock_guard<std::mutex> l(_m);
  _survey = false;
  _watch_hz = hz;
  _watch_kind = kind;
  set_mode(Mode::Watch);
}

void Radio::stream_test(int rate_sel, double seconds) {
  std::lock_guard<std::mutex> l(_m);
  _survey = false;
  set_mode(Mode::Test);
  _req_rate = rate_sel;
  _test_end_ms = static_cast<int64_t>(seconds * 1000);
}

void Radio::idle() {
  std::lock_guard<std::mutex> l(_m);
  _survey = false;
  set_mode(Mode::Idle);
}

void Radio::set_watch_rate(int rate_sel) {
  std::lock_guard<std::mutex> l(_m);
  _watch_rate = rate_sel;
  _fallback = false;
}

void Radio::set_max_rate(int rate_sel) {
  std::lock_guard<std::mutex> l(_m);
  _max_rate = rate_sel;
}

void Radio::set_gain(double db) {
  std::lock_guard<std::mutex> l(_m);
  _gain_db = db;
}

void Radio::set_scan_plan(std::vector<double> centres_hz) {
  std::lock_guard<std::mutex> l(_m);
  _scan_plan_override = std::move(centres_hz);
}

void Radio::set_survey_shots(std::vector<std::pair<double, double>> bands_mhz) {
  std::lock_guard<std::mutex> l(_m);
  _shots_bands = std::move(bands_mhz);
  if (_shots_bands.empty()) _shots.clear();
}

void Radio::long_cut() {
  if (_phase == StepPhase::SyncCheck && _step_shots && _cap.size() >= static_cast<size_t>(kCapture * _cap_fs))
    _long_failed = true;
}

bool Radio::wants_shot(double mhz) const {
  return std::any_of(_step_bands.begin(), _step_bands.end(),
                     [&](const std::pair<double, double> &b) { return mhz >= b.first && mhz <= b.second; });
}

std::vector<SurveyShot> Radio::survey_shots(int64_t since_ms) {
  std::lock_guard<std::mutex> l(_m);
  std::vector<SurveyShot> out;
  for (const auto &s : _shots) {
    const bool listed = std::any_of(_pilots.begin(), _pilots.end(), [&](const Pilot &p) {
      return p.digital.empty() && std::fabs(p.mhz - s.mhz) < 4;
    });
    if (listed && s.t_ms > since_ms) out.push_back(s);
  }
  return out;
}

void Radio::set_digital_scan(bool on) {
  std::lock_guard<std::mutex> l(_m);
  _digital_on = on;
}

void Radio::set_picture(const PictureOpts &p) {
  std::lock_guard<std::mutex> l(_m);
  _picture = p;
}

void Radio::record(double seconds, const std::string &prefix) {
  std::lock_guard<std::mutex> l(_m);
  _rec_req_s = seconds;
  _rec_req_prefix = prefix;
}

std::vector<Pilot> Radio::pilots() {
  std::lock_guard<std::mutex> l(_m);
  return _pilots;
}

void Radio::unpack(const Bank &b, std::vector<cf> &out) {
  const size_t ns = b.data.size() / 8;
  out.resize(ns);
  const uint8_t *p = b.data.data();
  for (size_t i = 0; i < ns; i++) {
    uint64_t w;
    std::memcpy(&w, p + 8 * i, 8);
    out[i] = cf(static_cast<float>(wsdr::la_i(w)), static_cast<float>(wsdr::la_q(w)));
  }
}

Radio::Got Radio::next_bank(Bank &b) {
  std::unique_lock<std::mutex> l(_qm);
  _qcv.wait_for(l, std::chrono::milliseconds(200), [&] { return !_q.empty() || _stop; });
  if (_q.empty()) {
    if (_rx && !_rx->status().running) {
      KP_LOGE("radio: receiver stopped: %s", _rx->status().error.c_str());
      return Got::Stopped;
    }
    return Got::Nothing;
  }
  b = std::move(_q.front());
  _q.pop_front();
  return Got::Bank;
}

void Radio::start_watch() {
  // Analog: at 40 MS/s with the chip's AGC, or 20 MS/s after a fallback (watch_fault). Both on a 40 MHz
  // channel: at 20 MHz width the OFDM CCA/AGC froze the LA in 120-sample runs (wifi-sdr RxSettings::wide).
  // HDZero: always 40 MS/s, no fallback, fixed gain (VideoKind).
  double hz;
  int rate;
  bool auto_gain;
  {
    std::lock_guard<std::mutex> l(_m);
    hz = _watch_hz;
    _cur_kind = _watch_kind;
    rate = _cur_kind == VideoKind::Hdzero ? 1 : std::max({_watch_rate, _max_rate, _fallback ? 2 : 1});
    auto_gain = _gain_db < 0;
    _watch_picture = _picture;  // a decoder rebuilt later in this watch (fallback, shift) keeps it
    _snr_db = -1;
    _hdz_level = 0;
  }
  const bool hdz = _cur_kind == VideoKind::Hdzero;
  _hdz_gc.reset();
  if (hdz && auto_gain) _hdz_gc = std::make_unique<HdzGain>(kHdzStartGainDb, _rx->caps().gain_max);
  _hdz_power = 0;
  _hdz_banks = 0;
  KP_LOGI("radio: watch %.3f MHz at %.0f MS/s%s", hz / 1e6, wsdr::Receiver::rate_of(rate) / 1e6,
          hdz ? ", HDZero" : "");
  _watch_faults.clear();
  _snr_psd.reset();
  _snr_t_ms = 0;
  tune(hz, rate, hdz);
}

void Radio::start_scan() {
  {
    std::lock_guard<std::mutex> l(_m);
    _plan = _scan_plan_override.empty() ? scan_plan() : _scan_plan_override;
    // the survey always lists digital signals (not the spectrum-only one: 2.4 GHz)
    if ((!_digital_on && !_survey) || (_survey && _survey_spectrum_only)) _digital.reset();
    else if (!_digital) _digital = std::make_unique<kpx::DigitalScan>();
    _step = 0;
  }
  _cap.clear();
  _phase = StepPhase::Retuned;
  _step_restarts = 0;
  _gain_retune = false;
  _pass = SurveyPass::Gapped;
  _to_check.clear();
  _step_found = {};
  _cut_steps.clear();
  _whole_spans.clear();
  _scan_start_ms = now_ms();
  if (_digital) _digital->reset();
  KP_LOGI("radio: scan, %zu steps", _plan.size());
  tune(_plan[0], 1);
}

void Radio::start_test() {
  int rate;
  {
    std::lock_guard<std::mutex> l(_m);
    rate = _req_rate;
    _test_result.clear();
  }
  _test_banks = _test_gaps = 0;
  _test_last_seq = 0;
  _test_t0_ms = 0;
  _test_fs = wsdr::Receiver::rate_of(rate);
  KP_LOGI("radio: stream test at %.1f MS/s", _test_fs / 1e6);
  tune(5769e6, rate);
}

void Radio::account_load(std::chrono::steady_clock::time_point t0) {
  _busy_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  const int64_t t = now_ms();
  if (t - _load_t0_ms < 1000) return;
  std::lock_guard<std::mutex> l(_m);
  _load = _busy_s / ((t - _load_t0_ms) / 1000.0);
  _busy_s = 0;
  _load_t0_ms = t;
  if (++_status_ticks % 5 == 0 && _mode == Mode::Watch && _cur_kind == VideoKind::Hdzero) {
    const HdzWatch::Stats h = _hdz->stats();
    const wsdr::RxStatus rs = _rx ? _rx->status() : wsdr::RxStatus{};
    KP_LOGI("status: watch %.1f MHz HDZero, cpu dsp %.0f%%, dropped usb %llu queue %llu, restarts %llu, late %llu "
            "missing %llu, %s %s evm %.1f dB fps %.0f frames %llu dropped %llu, gain %.0f dB level %.0f", _watch_hz / 1e6,
            _load * 100, (unsigned long long)_dropped.load(), (unsigned long long)h.queue_dropped,
            (unsigned long long)rs.restarts, (unsigned long long)late_banks(rs), (unsigned long long)missing_packets(rs),
            h.mode, h.locked ? "locked" : "searching", h.evm_db, h.fps, (unsigned long long)h.frames,
            (unsigned long long)h.dropped, _hdz_gain_db, _hdz_level);
  } else if (_status_ticks % 5 == 0 && _mode == Mode::Watch)
    KP_LOGI("status: watch %.1f MHz, cpu demod %.0f%% decode %.0f%%, dropped usb %llu decode %llu, restarts %llu, "
            "%s %s%s lock %.2f fps %.0f, acq %llu lost %llu rephase %llu, holds %llu, fields coasted %llu, "
            "sync snr %.0f, filter %.0f MHz (%llu changes)", _watch_hz / 1e6, _load * 100, _dload * 100,
            (unsigned long long)_dropped.load(), (unsigned long long)_ddropped.load(),
            (unsigned long long)(_rx ? _rx->status().restarts : 0), _vstats.std_name,
            _vstats.colour ? "colour" : "grey", _vstats.holding ? " held" : "", _vstats.lock_recent, _fps,
            (unsigned long long)_vstats.acquisitions, (unsigned long long)_vstats.losses,
            (unsigned long long)_vstats.rephases, (unsigned long long)_vstats.holds,
            (unsigned long long)_vstats.fields_coasted, _vstats.sync_snr, _vstats.filter_mhz,
            (unsigned long long)_vstats.filter_changes);
}

void Radio::dsp_loop() {
  boost_thread("dsp");
  Bank b;
  _load_t0_ms = now_ms();
  while (!_stop) {
    const Got got = next_bank(b);
    if (got == Got::Stopped) break;
    if (got == Got::Nothing) continue;
    const auto t0 = std::chrono::steady_clock::now();
    Mode mode;
    uint64_t epoch;
    {
      std::lock_guard<std::mutex> l(_m);
      mode = _mode;
      epoch = _mode_epoch;
    }
    if (epoch != _epoch_seen) {
      _epoch_seen = epoch;
      // a mode change: set the radio up for it (a new watch builds a new decoder). A recording does not carry
      // over: it would go on later, maybe on another channel, under the first one's centre_hz.
      abort_record("mode change");
      _fe.reset();
      _fe_gen = ~0u;
      _hdz->restart(0);  // what it still has queued is of the watch before
      _hdz_shift = NAN;
      switch (mode) {
      case Mode::Watch: start_watch(); break;
      case Mode::Scan: start_scan(); break;
      case Mode::Test: start_test(); break;
      case Mode::Idle: break;
      }
    }
    switch (mode) {
    case Mode::Watch: _cur_kind == VideoKind::Hdzero ? handle_watch_hdz(b) : handle_watch(b); break;
    case Mode::Scan: handle_scan(b); break;
    case Mode::Test: handle_test(b); break;
    case Mode::Idle: break;
    }
    {
      std::lock_guard<std::mutex> l(_qm);
      if (_pool.size() < _qcap) _pool.push_back(std::move(b.data));
    }
    account_load(t0);
  }
}

// A stream restart during a watch. At 40 MS/s, kFallbackFaults of them within kFallbackWindowMs switch the
// watch to 20 MS/s for the rest of the session; true when it did (the bank in hand is from the old stream).
bool Radio::watch_fault(double hz) {
  if (_fe_fs != 40e6) return false;
  const int64_t t = now_ms();
  _watch_faults.push_back(t);
  while (!_watch_faults.empty() && t - _watch_faults.front() > kFallbackWindowMs) _watch_faults.pop_front();
  if (static_cast<int>(_watch_faults.size()) < kFallbackFaults) return false;
  {
    std::lock_guard<std::mutex> l(_m);
    _fallback = true;
  }
  KP_LOGW("radio: 40 MS/s restarted %zu times in %lld s: watching at 20 MS/s from now on", _watch_faults.size(),
          static_cast<long long>(kFallbackWindowMs / 1000));
  _watch_faults.clear();
  _fe.reset();
  _fe_gen = ~0u;
  abort_record("fallback to 20 MS/s");  // the file's sample_rate would no longer hold
  tune(hz, 2);
  return true;
}

uint64_t Radio::banks_lost(const Bank &b) {
  const uint64_t lost = b.gen == _fe_gen && b.seq > _fe_seq ? b.seq - _fe_seq - 1 : 0;
  _fe_gen = b.gen;
  _fe_seq = b.seq;
  return lost;
}

void Radio::handle_watch_hdz(Bank &b) {
  double req;
  {
    std::lock_guard<std::mutex> l(_m);
    req = _req_hz;
  }
  // ignore banks from before the retune
  if (std::fabs(b.centre_hz + b.shift_hz - req) > 1e3 || b.fs != kFs) return;
  if (b.shift_hz != _hdz_shift) {  // a new watch, or the carrier sits elsewhere in the samples
    _hdz->restart(b.shift_hz);
    _hdz_shift = b.shift_hz;
    _fe_gen = ~0u;
  } else if (b.gen != _fe_gen) {
    // same settings: keep the decoder; it locks again onto the restarted stream within a frame
    KP_LOGW("radio: stream restarted (gen %u, %s), HDZero decoder keeps going", b.gen,
            _rx ? _rx->status().last_fault.c_str() : "");
  }
  const uint64_t missing = banks_lost(b);
  unpack(b, _iq);
  record_bank(b);
  _hdz->push(_iq.data(), _iq.size(), missing);
  for (size_t i = 0; i < _iq.size(); i += 16) _hdz_power += std::norm(_iq[i]);  // every 16th: enough for a level
  if (++_hdz_banks >= kHdzGainBanks) hdz_gain();
}

void Radio::hdz_gain() {
  const double rms = std::sqrt(_hdz_power / (_hdz_banks * ((_iq.size() + 15) / 16)));
  _hdz_power = 0;
  _hdz_banks = 0;
  {
    std::lock_guard<std::mutex> l(_m);
    _hdz_level = rms;
  }
  KP_LOGD("radio: HDZero window level %.0f at %.0f dB", rms, _hdz_gc ? _hdz_gc->gain() : _hdz_gain_db);
  if (!_hdz_gc) return;  // a fixed gain was chosen
  const double before = _hdz_gc->gain(), g = _hdz_gc->update(rms);
  if (g == before) return;
  // the gain alone: the stream follows it while it runs (wifi-sdr: a gain change on the 8812BU needs no restart)
  wsdr::RxSettings s = _rx->settings();
  s.gain_db = g;
  _rx->set(s);
  KP_LOGI("radio: HDZero level %.0f: gain %.0f -> %.0f dB", rms, before, g);
  std::lock_guard<std::mutex> l(_m);
  _hdz_gain_db = g;
}

void Radio::measure_snr(const std::vector<cf> &iq, double fs) {
  if (!_snr_psd) {
    if (now_ms() - _snr_t_ms < kSnrEveryMs) return;
    _snr_psd = std::make_unique<Psd>(1024);
    _snr_have = 0;
    _snr_need = static_cast<size_t>(kPsdSpan * fs);
  }
  _snr_psd->add(iq.data(), iq.size());
  _snr_have += iq.size();
  if (_snr_have < _snr_need) return;
  const float snr = read_carrier(_snr_psd->db(), fs, 0, std::min(kSnrSpan, 0.4 * fs)).snr_db;
  _snr_psd.reset();
  _snr_t_ms = now_ms();
  std::lock_guard<std::mutex> l(_m);
  _snr_db = snr;
}

void Radio::handle_watch(Bank &b) {
  double req;
  int req_rate;
  {
    std::lock_guard<std::mutex> l(_m);
    req = _req_hz;
    req_rate = _req_rate;
  }
  // ignore banks from before the retune (or the rate change of a fallback)
  if (std::fabs(b.centre_hz + b.shift_hz - req) > 1e3 || b.fs != wsdr::Receiver::rate_of(req_rate)) return;
  if (!_fe || b.fs != _fe_fs || b.shift_hz != _fe_shift) {
    _fe = std::make_shared<FrontEnd>(b.fs, b.shift_hz, _frames, DecoderOpts{}, _watch_picture);
    _dc.reset(b.fs);
    _fe_fs = b.fs;
    _fe_shift = b.shift_hz;
    _fe_gen = ~0u;  // nothing was lost before a new decoder's first bank
  } else if (b.gen != _fe_gen) {
    // same settings: keep the decoder; it re-phases onto the restarted stream within a few lines
    std::string why;
    if (_rx) why = _rx->status().last_fault;
    KP_LOGW("radio: stream restarted (gen %u, %s), decoder keeps going", b.gen, why.c_str());
    if (watch_fault(req)) return;
  }
  uint64_t lost = static_cast<uint64_t>(banks_lost(b) * (b.data.size() / 8) * (_fe->fs_demod() / b.fs));
  unpack(b, _iq);
  measure_snr(_iq, b.fs);
  record_bank(b);
  // The chip takes a running mean off its samples, which leaves stripes and trails in the picture of a strong signal
  // tuned this near its centre. On a weak one, or while the chip's own gain steps, it leaves the samples as they are.
  if (std::fabs(b.shift_hz) < kp::DcRestore::kNearHz) _dc.run(_iq.data(), _iq.size());
  std::vector<float> d;
  {
    std::lock_guard<std::mutex> l(_dqm);
    if (!_dpool.empty()) {
      d = std::move(_dpool.back());
      _dpool.pop_back();
    }
  }
  _fe->demod(_iq.data(), _iq.size(), d);
  {
    std::lock_guard<std::mutex> l(_dqm);
    _dq.push_back(DBlock{_fe, std::move(d), lost, _epoch_seen});
    if (_dq.size() > 128) {  // ~26 ms behind: drop the oldest (the decoder is told, and runs on over it)
      DBlock &oldest = _dq.front(), &next = _dq[1];
      if (oldest.fe == next.fe) next.lost += oldest.lost + oldest.d.size();
      _dpool.push_back(std::move(oldest.d));
      _dq.pop_front();
      _ddropped++;
    }
  }
  _dqcv.notify_one();
}

// Debug recording: the watched IQ as int16 (LA value << 4, as wsdr_probe writes .cs16), whole banks.
void Radio::record_bank(const Bank &b) {
  if (!_rec) {
    double secs;
    std::string prefix;
    {
      std::lock_guard<std::mutex> l(_m);
      secs = _rec_req_s;
      prefix = _rec_req_prefix;
      _rec_req_s = 0;
    }
    if (secs <= 0) return;
    _rec = std::fopen((prefix + ".cs16").c_str(), "wb");
    if (!_rec) {
      KP_LOGE("record: cannot open %s.cs16", prefix.c_str());
      return;
    }
    std::setvbuf(_rec, nullptr, _IOFBF, 1 << 20);
    _rec_prefix = prefix;
    _rec_left = static_cast<uint64_t>(secs * b.fs);
    _rec_samples = 0;
    _rec_fs = b.fs;
    _rec_centre = b.centre_hz;
    _rec_shift = b.shift_hz;
    KP_LOGI("record: %.1f s at %.0f MS/s -> %s.cs16", secs, b.fs / 1e6, prefix.c_str());
  }
  if (_rec_samples == 0) _rec_gaps.clear();
  else if (b.gen != _rec_gen || b.seq != _rec_seq + 1) _rec_gaps.push_back(_rec_samples);
  _rec_seq = b.seq;
  _rec_gen = b.gen;
  const size_t ns = std::min<uint64_t>(_iq.size(), _rec_left);
  std::vector<int16_t> buf(2 * ns);
  for (size_t i = 0; i < ns; i++) {
    buf[2 * i] = static_cast<int16_t>(static_cast<int>(_iq[i].real()) * 16);
    buf[2 * i + 1] = static_cast<int16_t>(static_cast<int>(_iq[i].imag()) * 16);
  }
  if (std::fwrite(buf.data(), 4, ns, _rec) != ns) {
    abort_record("write failed (disk full?)");
    return;
  }
  _rec_left -= ns;
  _rec_samples += ns;
  if (_rec_left == 0) {
    std::fclose(_rec);
    _rec = nullptr;
    if (FILE *j = std::fopen((_rec_prefix + ".json").c_str(), "w")) {
      std::string gap_at;
      for (size_t g = 0; g < _rec_gaps.size() && g < 1000; g++)
        gap_at += (g ? "," : "") + std::to_string(_rec_gaps[g]);
      std::fprintf(j, "{\"format\":\"cs16\",\"sample_rate\":%.0f,\"centre_hz\":%.0f,\"shift_hz\":%.0f,\"samples\":%llu,"
                   "\"gaps\":%zu,\"gap_at\":[%s],\"source\":\"kepyur watch\"}\n", _rec_fs, _rec_centre, _rec_shift,
                   (unsigned long long)_rec_samples, _rec_gaps.size(), gap_at.c_str());
      std::fclose(j);
    }
    KP_LOGI("record: done, %llu samples -> %s.cs16", (unsigned long long)_rec_samples, _rec_prefix.c_str());
  }
}

// A debug recording cut short (mode change, fallback, close, write error): the .cs16 is closed as it is and gets
// no .json, so the GUI reports it incomplete instead of taking it for a good one. A request not started yet is
// dropped too: it would start on whatever is watched next. DSP thread (or with it stopped).
void Radio::abort_record(const char *why) {
  {
    std::lock_guard<std::mutex> l(_m);
    _rec_req_s = 0;
  }
  if (!_rec) return;
  std::fclose(_rec);
  _rec = nullptr;
  KP_LOGW("record: %s.cs16 cut short (%s) after %llu samples, no .json", _rec_prefix.c_str(), why,
          (unsigned long long)_rec_samples);
}

void Radio::decode_loop() {
  boost_thread("decode");
  std::shared_ptr<FrontEnd> cur;
  double busy = 0;
  int64_t t0 = now_ms();
  while (!_stop) {
    DBlock blk;
    {
      std::unique_lock<std::mutex> l(_dqm);
      _dqcv.wait_for(l, std::chrono::milliseconds(200), [&] { return !_dq.empty() || _stop; });
      if (_dq.empty()) continue;
      blk = std::move(_dq.front());
      _dq.pop_front();
    }
    const auto ta = std::chrono::steady_clock::now();
    if (blk.fe != cur) {
      cur = blk.fe;
      _frames_at_last = 0;
      _fps_t0_ms = now_ms();
    }
    // (over a longer hole the decoder finds the lines again by itself)
    if (blk.lost && blk.lost <= FrontEnd::kLostMostS * cur->fs_demod()) cur->lost(blk.lost);
    cur->decode(blk.d);
    busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - ta).count();
    {
      std::lock_guard<std::mutex> l(_dqm);
      if (_dpool.size() < 256) _dpool.push_back(std::move(blk.d));
    }
    const int64_t t = now_ms();
    if (t - _fps_t0_ms >= 1000) {
      const auto s = cur->stats();
      std::lock_guard<std::mutex> l(_m);
      if (blk.epoch == _mode_epoch) {
        _vstats = s;
        _vstats_ms = t;
        _fps = static_cast<float>((s.frames - _frames_at_last) * 1000.0 / (t - _fps_t0_ms));
      }
      _frames_at_last = s.frames;
      _fps_t0_ms = t;
    }
    if (t - t0 >= 1000) {
      std::lock_guard<std::mutex> l(_m);
      _dload = busy / ((t - t0) / 1000.0);
      busy = 0;
      t0 = t;
    }
  }
}

void Radio::handle_scan(Bank &b) {
  if (_step >= _plan.size()) return;
  const bool narrow = _pass == SurveyPass::NarrowRecheck;
  const double req = narrow ? _to_check.back().hz : _plan[_step];
  int rate = 1;
  if (narrow) {
    std::lock_guard<std::mutex> l(_m);
    rate = _req_rate;
  }
  if (std::fabs(b.centre_hz + b.shift_hz - req) > 1e3 || b.fs != wsdr::Receiver::rate_of(rate)) return;
  if (!capture(b)) {
    if (_step_restarts >= kStepRestarts) skip_step(req);
    return;
  }
  if (_phase == StepPhase::Spectrum && !spectrum_step(req)) return;
  scan_step_done();
}

bool Radio::capture(const Bank &b) {
  // survey: the step taken again streaming, on the same frequency: banks still gapped are from before the change
  if (_pass != SurveyPass::Gapped && b.gapped) return false;
  // the step taken again with less gain: banks at the old one still come, as many as were queued while the step was
  // analysed (measured in WebAssembly: ~50, more than kSettleBanks). A gapped stream always restarts for a new gain
  if (_gain_retune && b.gen == _cap_gen) return false;
  // a new stream run: seq carries on across restarts, only gen tells. Its samples do not follow the ones before
  // and the chip settles again, so the step starts over
  if (b.gen != _cap_gen) {
    _cap_gen = b.gen;
    long_cut();
    if (_phase != StepPhase::Retuned) {  // not the restart of its own retune
      _step_restarts++;
      KP_LOGI("scan: %.1f MHz: stream restarted during the step (%d)", _plan[_step] / 1e6, _step_restarts);
    }
    _phase = StepPhase::Retuned;
    _gain_retune = false;
  }
  if (_phase == StepPhase::Retuned) {
    _phase = StepPhase::Settling;
    _settle = kSettleBanks;
    _cap.clear();
    _humps.clear();
  }
  if (_phase == StepPhase::Settling) {
    if (_settle > 0) {
      _settle--;
      _cap_last_seq = b.seq;
      return false;
    }
    _phase = StepPhase::Spectrum;  // first just enough for the spectrum
    if (_pass == SurveyPass::NarrowRecheck) {  // its spectrum is known: straight to the sync check
      _phase = StepPhase::SyncCheck;
      _humps = {_to_check.back().hump};
      _humps[0].offset_hz = _to_check.back().hz - b.centre_hz;
    }
  }
  if (!_cap.empty() && b.seq != _cap_last_seq + 1) {  // a gap: start the capture over
    long_cut();
    _cap.clear();
  }
  _cap_last_seq = b.seq;
  _cap_centre = b.centre_hz;
  _cap_fs = b.fs;
  const bool longer = _step_shots && !_long_failed;
  const double secs = _phase == StepPhase::Spectrum ? kPsdSpan : longer ? kShotCapture : kCapture;
  const size_t need = static_cast<size_t>(secs * b.fs);
  const size_t ns = b.data.size() / 8;
  const uint8_t *p = b.data.data();
  for (size_t i = 0; i < ns && _cap.size() < need; i++) {
    uint64_t w;
    std::memcpy(&w, p + 8 * i, 8);
    _cap.emplace_back(static_cast<int16_t>(wsdr::la_i(w)), static_cast<int16_t>(wsdr::la_q(w)));
  }
  return _cap.size() >= need;
}

Radio::SurveyView Radio::survey_view(double req) const {
  std::lock_guard<std::mutex> l(_m);
  SurveyView v;
  v.survey = _survey;
  v.spectrum_only = _survey && _survey_spectrum_only;
  v.gapped = gapped_pass();
  if (_survey) v.shots = _shots_bands;
  v.floor_hint = _grid.reference(_cap_centre);
  v.gain = survey_gain(req);
  v.grid_lo = _grid.lo_hz();
  v.lo = _survey_lo;
  v.hi = _survey_hi;
  v.max_rate = _max_rate;
  return v;
}

bool Radio::spectrum_step(double req) {
  // spectrum first: a step with no candidate is done now; otherwise keep capturing for the sync check
  std::vector<cf> x(_cap.size());
  for (size_t i = 0; i < _cap.size(); i++) x[i] = cf(_cap[i].real(), _cap[i].imag());
  Psd psd(1024);
  psd.add(x.data(), x.size());
  const std::vector<float> psd_db = psd.db();
  _spectrum_centre = _cap_centre;
  _humps = find_humps(psd_db, kFs, kEdge);
  const SurveyView sv = survey_view(req);
  // a scan passes only once: a step that clips is taken again now, with less gain (the survey, in its next sweep)
  if (sv.gapped && !sv.survey && survey_step(x, req, sv)) {
    _gain_retune = true;
    tune(req, 1);
    _phase = StepPhase::Retuned;
    return false;
  }
  _step_shots = false;
  _step_bands = sv.shots;
  add_pinned_humps(psd_db, req);
  // the survey streams gapped (one bank of ~0.2 ms, then a gap): fine for the spectrum, but the digital scan's
  // timing (band_duty, tdd_frame) needs contiguous samples. A step with a block that may be digital is taken
  // again streaming, as for the video sync check, and that capture replaces this one. Measured with a real DJI
  // in R2: gapped, its 2.5 ms frame read as 1.28 ms (every burst and gap half as long) and it was never listed.
  const bool gapped = sv.gapped;
  // spectrum only (2.4 GHz): no video sync or digital checks, just the spectrum of every step
  if (sv.spectrum_only) _humps.clear();
  if (_digital && !sv.spectrum_only) _digital->analyse(psd_db, x.data(), x.size(), kFs, kEdge);
  const bool narrow = sv.max_rate != 1;  // no timing then: it needs the whole step, contiguous
  const bool digital_timing = gapped && !narrow && !sv.spectrum_only && _digital && _digital->wants_timing(_cap_centre);
  if (digital_timing) KP_LOGI("survey: %.1f MHz taken again streaming, for the digital scan", req / 1e6);
  if (_pass == SurveyPass::DigitalRecheck) _humps.clear();  // already checked: no second sync check
  if (!sv.survey) {  // the survey keeps its fixed steps: they tile its spectrum
    for (const auto &h : _humps)  // whole here: an edge of it cut in another step needs no step of its own
      _whole_spans.emplace_back(_cap_centre + h.offset_hz - h.width_hz / 2, _cap_centre + h.offset_hz + h.width_hz / 2);
    add_cut_steps(psd_db);
  }
  if (gapped && sv.survey) {  // (a step taken again to check a candidate is already counted)
    survey_step(x, req, sv);
    skip_known_humps();
  }
  if (gapped && narrow && !_humps.empty()) {
    _gapped_mhz = hump_mhz(true);
    for (const auto &h : _humps) _to_check.push_back({_cap_centre + h.offset_hz, h});
    _pass = SurveyPass::NarrowRecheck;
    start_narrow_check();
    return false;
  }
  if (gapped && (!_humps.empty() || digital_timing)) {
    // the video sync check needs contiguous samples, and the survey streams gapped: the same step again,
    // streaming (the humps are found again on its spectrum)
    _pass = _humps.empty() ? SurveyPass::DigitalRecheck : SurveyPass::Recheck;
    _gapped_mhz = hump_mhz(true);  // the retune clears _humps; skip_step still needs the ones really seen
    tune(req, 1);
    _phase = StepPhase::Retuned;
    return false;
  }
  if (!_humps.empty()) {
    // a picture only of the pilots asked for: only their steps capture longer
    _step_shots = std::any_of(_humps.begin(), _humps.end(),
                              [&](const Hump &h) { return wants_shot((_cap_centre + h.offset_hz) / 1e6); });
    _phase = StepPhase::SyncCheck;
    return false;
  }
  return true;
}

void Radio::start_narrow_check() {
  const double hz = _to_check.back().hz;
  int rate;
  {
    std::lock_guard<std::mutex> l(_m);
    rate = _max_rate;
  }
  _step_shots = wants_shot(hz / 1e6);
  _long_failed = false;
  _step_restarts = 0;
  tune(hz, rate);
  _phase = StepPhase::Retuned;
}

bool Radio::survey_step(const std::vector<cf> &x, double req, const SurveyView &sv) {
  // measured gain dB under the survey's: back to its scale (the hint comes in that scale)
  const double corr = kSurveyGainDb - sv.gain;
  // [-reach, +reach) of the centre; with a band (survey(lo, hi)), the end steps out to its edges
  double from = -kSurveyReach, to = kSurveyReach;
  if (sv.hi > sv.lo) {
    if (_step == 0) from = std::min(from, std::max(-kSurveyEdgeReach, sv.lo - _cap_centre));
    if (_step + 1 == _plan.size()) to = std::max(to, std::min(kSurveyEdgeReach, sv.hi - _cap_centre));
  }
  SurveyStep st = survey_measure(x.data(), x.size(), _cap_centre, kFs, from, to, sv.grid_lo,
                                 sv.floor_hint > 0 ? sv.floor_hint / std::pow(10.0, corr / 10) : 0);
  survey_scale(st, corr);
  const bool clipped = st.clip > kSurveyClipMax;
  std::lock_guard<std::mutex> l(_m);
  if (mode_changed()) return false;  // another order came in: this step is not from its survey
  const long key = std::lround(req / 1e3);
  if (clipped && sv.gain > kSurveyGainMin) {
    // a strong signal close by clips the ADC: its spurious products would read as interference. Not
    // counted; next sweep with less gain
    _survey_gain[key] = std::max(kSurveyGainMin, sv.gain - kSurveyGainStepDown);
    KP_LOGI("survey: %.1f MHz clips (%.3f%% of samples): gain %.0f -> %.0f dB", req / 1e6, st.clip * 100.0,
            sv.gain, _survey_gain[key]);
    return true;
  }
  if (_survey) _grid.merge(st, static_cast<double>(now_ms()) / 1e3);
  if (!clipped && st.peak_abs < kSurveyRaiseUnder && sv.gain < kSurveyGainDb)
    _survey_gain[key] = std::min(kSurveyGainDb, sv.gain + kSurveyGainStepUp);
  return false;
}

void Radio::skip_known_humps() {
  if (_humps.empty()) return;
  // humps checked in the last few sweeps are not checked again: a pilot with video stays listed, a hump
  // without (a spur of the chip) is left alone. A step with a pilot whose picture is asked for is checked every
  // sweep: the worst moment of its video. Measured with the adapter (once every 5 sweeps): 1 picture in 10 sweeps
  for (const auto &h : _humps)
    if (wants_shot((_cap_centre + h.offset_hz) / 1e6)) return;
  std::lock_guard<std::mutex> l(_m);
  const int sw = _grid.sweeps();
  for (const auto &h : _humps) {
    const double mhz = (_cap_centre + h.offset_hz) / 1e6;
    const auto k = std::find_if(_survey_known.begin(), _survey_known.end(), [&](const SurveyKnown &s) {
      return std::fabs(s.mhz - mhz) < 3 && sw - s.sweep < kSurveyRecheckSweeps;
    });
    if (k == _survey_known.end()) return;
  }
  keep_pilots_at(hump_mhz());
  _humps.clear();
}

std::vector<double> Radio::hump_mhz(bool found_only) const {
  std::vector<double> out;
  for (const auto &h : _humps)
    if (!found_only || h.width_hz > 0) out.push_back((_cap_centre + h.offset_hz) / 1e6);
  return out;
}

void Radio::keep_pilots_at(const std::vector<double> &mhz) {
  for (double f : mhz)
    for (auto &p : _pilots)
      if (p.digital.empty() && std::fabs(p.mhz - f) < 4) p.seen_ms = now_ms();
}

void Radio::add_pinned_humps(const std::vector<float> &psd_db, double req) {
  // a pinned pilot (its picture asked for: _step_bands) is checked in its channel even with no hump there. As it
  // gets weaker its hump goes before its video does, and its worse video is what a race watches. Measured with the
  // adapter (2026-12-03): the VTX carried away lost its hump within a sweep, never between 6 and 12 dB, and the race
  // saw no worse video and kept no picture. In its nearest step only: one check per sweep
  // Where its VTX was last seen, if it is in the band: a VTX off its channel, checked at the channel's centre, locked
  // 4 MHz away and was listed twice (measured with the adapter, 2026-12-21: B7 5847 pinned, the VTX at 5843; the race
  // took the real one for another pilot on its channel)
  std::vector<double> seen_mhz;
  {
    std::lock_guard<std::mutex> l(_m);
    for (const auto &p : _pilots)
      if (p.digital.empty()) seen_mhz.push_back(p.mhz);
  }
  for (const auto &[lo, hi] : _step_bands) {
    const double mid = (lo + hi) / 2 * 1e6;
    double c = mid, nearest = HUGE_VAL;  // the channel's centre, or the pilot in the band nearest to it
    for (double f : seen_mhz)
      if (f >= lo && f <= hi && std::fabs(f * 1e6 - mid) < nearest) {
        nearest = std::fabs(f * 1e6 - mid);
        c = f * 1e6;
      }
    // the step whose capture is centred nearest (each capture sits shift away from its step, the same in all): its
    // hump whole there, not cut by the edge of the next one (measured in radio_sim: 5843 checked from the 5853 step
    // read 28 dB, from 5833 31)
    const double shift = req - _cap_centre;
    const auto own = std::min_element(_plan.begin(), _plan.end(), [&](double a, double b) {
      return std::fabs(a - shift - c) < std::fabs(b - shift - c);
    });
    if (own == _plan.end() || *own != req) continue;
    const double off = c - _cap_centre;
    const bool seen = std::any_of(_humps.begin(), _humps.end(), [&](const Hump &h) {
      return std::fabs(h.offset_hz - off) < (hi - lo) / 2 * 1e6;
    });
    if (seen || std::fabs(off) > kEdge) continue;
    _humps.push_back(Hump{off, 0, 0, level_at(psd_db, off, 3e6)});
  }
}

// find_humps lists only humps whole inside the step's +-kEdge. With steps kStep apart that is sure only up to
// 2 x kEdge - kStep = 13 MHz wide, and a VTX close by is 14-17 MHz wide: measured, F4 at 5800 MHz (5792-5809)
// was cut by the edge of both the 5790 and the 5810 MHz steps in 3 scans of 4 and never listed. A signal cut by
// one edge of this step gets a step of its own right after this one, centred kCutReach inside the end of it that
// is seen here. Not one cut by both edges: wider than the step, not a VTX (a WiFi block).
void Radio::add_cut_steps(const std::vector<float> &psd_db) {
  for (const auto &r : kpx::find_wide_regions(psd_db, kFs, kEdge)) {
    if (r.clip_lo == r.clip_hi || r.snr_db < kCutMinSnrDb) continue;
    const double f0 = _cap_centre + r.f0_hz, f1 = _cap_centre + r.f1_hz;  // the part seen in this step
    const double c = r.clip_hi ? f0 + kCutReach : f1 - kCutReach;
    // the other half of a signal that already has its step (seen cut at the other edge of the step before), one
    // that does not fit in that step either (a 40 MHz DJI: the same step was added 7 times, of kMaxCutSteps), or
    // the edge of one already seen whole in another step (measured: R3 whole in the 5730 MHz step, its top cut
    // by the 5750 one's low edge)
    bool done = false;
    for (double s : _cut_steps) done = done || (f0 > s - kEdge && f1 < s + kEdge) || std::fabs(c - s) < kSameStep;
    for (const auto &[w0, w1] : _whole_spans) done = done || std::min(f1, w1) - std::max(f0, w0) > 0.5 * (f1 - f0);
    if (done || _cut_steps.size() >= kMaxCutSteps) continue;
    _cut_steps.push_back(c);
    {
      std::lock_guard<std::mutex> l(_m);  // status_json() reads its size
      _plan.insert(_plan.begin() + static_cast<std::ptrdiff_t>(_step) + 1, c);
    }
    KP_LOGI("scan: %.1f MHz step, signal %.1f..%.1f MHz cut by the %s edge (%.1f dB): extra step at %.1f MHz",
            _cap_centre / 1e6, f0 / 1e6, f1 / 1e6, r.clip_hi ? "high" : "low", r.snr_db, c / 1e6);
  }
}

void Radio::check_humps(double centre, double fs, bool recheck) {
  std::vector<cf> x(_humps.empty() ? 0 : _cap.size());
  for (size_t i = 0; i < x.size(); i++) x[i] = cf(_cap[i].real(), _cap[i].imag());
  for (const auto &h : _humps) {
    // the sync check as without pictures: on the first kCapture
    const auto vc = check_video(x.data(), std::min(x.size(), static_cast<size_t>(kCapture * fs)), fs, h.offset_hz);
    const double mhz = (centre + h.offset_hz) / 1e6;
    if (recheck) _step_found.checked.push_back({mhz, vc.video, 0});
    KP_LOGI("scan: %.1f MHz hump %+.2f MHz (%.1f MHz wide, %.1f dB) -> %s %s lock %.2f", centre / 1e6,
            h.offset_hz / 1e6, h.width_hz / 1e6, h.snr_db, vc.video ? "VIDEO" : "no video", vc.std_name, vc.lock);
    if (!vc.video) continue;
    Pilot pl;
    pl.mhz = mhz;
    const auto *ch = nearest_channel(mhz);
    pl.name = ch ? ch->name : "";
    pl.std_name = vc.std_name;
    pl.snr_db = h.snr_db;
    pl.lock = vc.lock;
    pl.seen_ms = now_ms();
    _step_found.pilots.push_back(pl);
    // only with the longer capture (not after a restart, kCapture) and inside the bands asked for
    if (_step_shots && x.size() >= static_cast<size_t>(kShotCapture * fs) && wants_shot(mhz)) {
      const auto t0 = std::chrono::steady_clock::now();
      SurveyShot sh = take_shot(x.data(), x.size(), fs, h.offset_hz);
      KP_LOGI("survey: %.1f MHz picture %s (%.0f ms)", mhz, sh.rgbx.empty() ? "none" : "taken",
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      if (sh.rgbx.empty()) continue;
      sh.mhz = mhz;
      sh.snr_db = h.snr_db;
      sh.t_ms = pl.seen_ms;
      _step_found.shots.push_back(std::move(sh));
    }
  }
}

void Radio::add_digital_pilots() {
  std::vector<Pilot> &found = _step_found.pilots;
  if (_digital)
    for (const auto &d : _digital->step_done(_spectrum_centre)) {
      const double mhz = d.centre_hz / 1e6;
      // analog video already found there (its sync check passed): that is what it is
      if (std::any_of(found.begin(), found.end(), [&](const Pilot &p) { return std::fabs(p.mhz - mhz) < 4; }))
        continue;
      Pilot pl;
      pl.mhz = mhz;
      const auto *ch = nearest_channel(mhz, 3.0);
      pl.name = ch ? ch->name : "";
      pl.snr_db = d.snr_db;
      pl.seen_ms = now_ms();
      pl.digital = kpx::kind_code(d.kind);
      pl.bw_mhz = static_cast<float>(d.width_hz / 1e6);
      found.push_back(pl);
    }
}

void Radio::merge_pilots(std::vector<SurveyKnown> &checked, const std::vector<Pilot> &found) {
  for (auto &c : checked) {  // survey: remember what this check found
    c.sweep = _grid.sweeps();
    _survey_known.erase(std::remove_if(_survey_known.begin(), _survey_known.end(),
                                       [&](const SurveyKnown &k) { return std::fabs(k.mhz - c.mhz) < 3; }),
                        _survey_known.end());
    _survey_known.push_back(c);
  }
  for (const auto &f : found) {
    auto it = std::find_if(_pilots.begin(), _pilots.end(), [&](const Pilot &p) { return std::fabs(p.mhz - f.mhz) < 4; });
    // survey: the first sighting in a new sweep is how it is now, however much weaker (a race watches its video get
    // worse; measured: R1 checked at 20 dB, the status kept 42.4). Within a sweep (a pilot whole in two steps), or in
    // a scan, prefer the newer sighting unless much weaker
    const bool new_sweep = _survey && it != _pilots.end() && it->seen_ms < _sweep_start_ms;
    if (it == _pilots.end()) _pilots.push_back(f);
    else if (new_sweep || f.snr_db >= it->snr_db - 3) *it = f;
    else it->seen_ms = f.seen_ms;
  }
  std::sort(_pilots.begin(), _pilots.end(), [](const Pilot &a, const Pilot &b) { return a.snr_db > b.snr_db; });
  if (!_survey) return;
  // survey: an analog VTX has a copy of its signal ~12 MHz away, a few dB weaker, whose video can lock too
  // (measured: R3 at 5731.4 MHz 35 dB and 5743.4 MHz 32 dB, lock 0.75). An analog pilot that close to a
  // stronger one is taken as that copy, not as another pilot (two real ones that close would be unflyable)
  std::vector<Pilot> kept;
  for (const auto &p : _pilots) {  // strongest first
    const bool copy = p.digital.empty() && std::any_of(kept.begin(), kept.end(), [&](const Pilot &k) {
      return k.digital.empty() && std::fabs(k.mhz - p.mhz) < kSurveySidebandMhz && k.snr_db >= p.snr_db + 2;
    });
    if (!copy) kept.push_back(p);
  }
  _pilots.swap(kept);
}

void Radio::merge_shots(std::vector<SurveyShot> &shots) {
  for (auto &n : shots) {
    auto it = std::find_if(_shots.begin(), _shots.end(),
                           [&](const SurveyShot &s) { return std::fabs(s.mhz - n.mhz) < 4; });
    if (it == _shots.end()) _shots.push_back(std::move(n));
    else *it = std::move(n);
  }
}

void Radio::end_sweep() {
  // survey: sweep again; pilots not seen for kSurveyLostSweeps sweeps are gone
  _grid.end_sweep();
  const int64_t t = now_ms();
  _sweep_ms = t - _sweep_start_ms;
  _sweep_start_ms = t;
  const int64_t keep = t - kSurveyLostSweeps * std::max<int64_t>(_sweep_ms, 1000);
  _pilots.erase(std::remove_if(_pilots.begin(), _pilots.end(), [&](const Pilot &p) { return p.seen_ms < keep; }),
                _pilots.end());
}

void Radio::end_scan() {
  // after a scan: the pilot watched before, if still there, else the strongest seen in this scan. Only pilots
  // seen in this scan: _pilots keeps older ones, and a VTX moved to another channel left one behind that the
  // scan went back to (measured: F4 seen at 00:36, the VTX moved to R3, the 00:40 scan found R3 and watched F4)
  double next_watch = 0;
  // the kind goes with the pilot: one with video sync is analog, whatever was watched before the scan (measured with
  // a simulated receiver: from HDZero, the scan found an analog VTX and decoded it as HDZero, without a picture)
  VideoKind kind = _watch_kind;
  for (const auto &p : _pilots)
    if (_resume_hz > 0 && p.seen_ms >= _scan_start_ms && std::fabs(p.mhz * 1e6 - _resume_hz) < 4e6) {
      next_watch = p.mhz * 1e6;
      kind = p.digital.empty() ? VideoKind::Analog : _watch_kind;
    }
  if (next_watch == 0)
    for (const auto &p : _pilots)
      if (p.seen_ms >= _scan_start_ms && p.digital.empty()) {  // a digital one shows no picture
        next_watch = p.mhz * 1e6;
        kind = VideoKind::Analog;
        break;
      }
  if (next_watch == 0 && _resume_hz > 0) next_watch = _resume_hz;
  KP_LOGI("scan: done, %zu pilot(s)%s", _pilots.size(), next_watch > 0 ? ", watching" : "");
  if (next_watch > 0) {
    _watch_hz = next_watch;
    _watch_kind = kind;
    set_mode(Mode::Watch);
  } else {
    set_mode(Mode::Idle);
  }
}

void Radio::skip_step(double req) {
  KP_LOGW("scan: %.1f MHz: the stream restarted %d times in this step, skipped", req / 1e6, _step_restarts);
  // survey: a pilot whose hump the gapped pass still saw is still there, even if its video could not be checked.
  // Measured with the 8812BU: a VTX close by (R1, 53 dB) made its step skip in 13 of ~16 sweeps; it was forgotten
  // after kSurveyLostSweeps and the advisor took its hump for a busy WiFi network
  if (_pass == SurveyPass::Recheck) {
    std::lock_guard<std::mutex> l(_m);
    keep_pilots_at(_gapped_mhz);
  }
  _humps.clear();
  // its spectrum (and the digital scan's analyse) was taken only if the survey was taking it again, streaming
  scan_step_done(_pass != SurveyPass::Gapped);
}

void Radio::scan_step_done(bool measured) {
  const double centre = _cap_centre;  // the samples are centred on the hardware centre, not the request
  // start the next retune now; the chip settles while this step is analysed
  const bool recheck = _pass != SurveyPass::Gapped;
  if (_pass == SurveyPass::NarrowRecheck) {
    _to_check.pop_back();
    if (!_to_check.empty()) {  // the step goes on with its next candidate
      check_humps(centre, _cap_fs, recheck);
      start_narrow_check();
      return;
    }
  }
  _pass = SurveyPass::Gapped;  // survey: back to gapped
  _step_restarts = 0;
  _long_failed = false;
  {
    std::lock_guard<std::mutex> l(_m);  // status_json() reads it
    _step++;
  }
  if (_step < _plan.size()) {
    tune(_plan[_step], 1);
    _phase = StepPhase::Retuned;
  }
  if (measured) {
    check_humps(centre, _cap_fs, recheck);
    add_digital_pilots();
  }
  StepFound found = std::move(_step_found);
  _step_found = {};
  const bool done = _step >= _plan.size();
  bool restart = false;
  {
    std::lock_guard<std::mutex> l(_m);
    // another order (stop, watch, survey...) came in while this step was analysed: it stands, and the DSP loop
    // starts it with the next bank. Ending the scan here would overwrite it
    if (mode_changed()) return;
    merge_pilots(found.checked, found.pilots);
    merge_shots(found.shots);
    if (done && _survey) {
      end_sweep();
      restart = true;
    } else if (done) {
      end_scan();
    }
  }
  _cap.clear();
  if (restart) {
    {
      std::lock_guard<std::mutex> l(_m);  // status_json() reads it
      _step = 0;
    }
    _phase = StepPhase::Retuned;
    if (_digital) _digital->next_sweep();
    tune(_plan[0], 1);
  }
}

void Radio::handle_test(Bank &b) {
  if (std::fabs(b.fs - _test_fs) > 1) return;
  const int64_t t = now_ms();
  if (_test_t0_ms == 0) {
    _test_t0_ms = t;
    _test_last_seq = b.seq;
    _test_gen = b.gen;
    _test_runs = 1;
    KP_LOGI("test: first bank at %.1f MS/s (gen %u)", b.fs / 1e6, b.gen);
  } else if (b.gen != _test_gen) {
    _test_gen = b.gen;  // a stream restart (seq starts over): counted as a run, not as a gap
    _test_runs++;
    KP_LOGW("test: stream restarted (gen %u): %s", b.gen, _rx->status().last_fault.c_str());
  } else if (b.seq != _test_last_seq + 1) {
    _test_gaps++;
  }
  _test_last_seq = b.seq;
  _test_banks++;
  const double el = (t - _test_t0_ms) / 1000.0;
  const double expect = el * b.fs / wsdr::Stream8822b::kBankSamples;
  std::ostringstream o;
  o << "{\"rate_msps\":" << b.fs / 1e6 << ",\"seconds\":" << el << ",\"banks\":" << _test_banks
    << ",\"expected\":" << static_cast<uint64_t>(expect) << ",\"seq_gaps\":" << _test_gaps
    << ",\"stream_runs\":" << _test_runs
    << ",\"restarts\":" << _rx->status().restarts << ",\"queue_dropped\":" << _dropped.load()
    << ",\"done\":" << (el * 1000 >= _test_end_ms ? "true" : "false") << "}";
  std::lock_guard<std::mutex> l(_m);
  if (mode_changed()) return;
  _test_result = o.str();
  if (el * 1000 >= _test_end_ms) {
    KP_LOGI("test: result %s", _test_result.c_str());
    set_mode(Mode::Idle);
  }
}

static std::string jstr(const std::string &s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (static_cast<unsigned char>(c) < 0x20) continue;
    o += c;
  }
  return o + "\"";
}

std::string Radio::status_json() {
  std::ostringstream o;
  wsdr::RxStatus rs;
  if (_rx) rs = _rx->status();
  std::lock_guard<std::mutex> l(_m);
  static const char *modes[] = {"idle", "scan", "watch", "test"};
  o << "{\"open\":" << (_open ? "true" : "false") << ",\"usb3\":" << (_superspeed ? "true" : "false")
    << ",\"chip\":" << jstr(_chip) << ",\"rx_state\":" << jstr(wsdr::rx_state_name(rs.state))
    << ",\"rx_error\":" << jstr(rs.error) << ",\"last_fault\":" << jstr(rs.last_fault)
    << ",\"mode\":\"" << modes[static_cast<int>(_mode)] << "\",\"freq_hz\":" << _req_hz
    << ",\"watch_hz\":" << _watch_hz << ",\"fs\":" << rs.fs << ",\"banks\":" << _banks.load()
    << ",\"dropped\":" << _dropped.load() << ",\"decode_dropped\":" << _ddropped.load()
    << ",\"restarts\":" << rs.restarts << ",\"dsp_load\":" << _load << ",\"decode_load\":" << _dload
    << ",\"watch_msps\":" << (_mode == Mode::Watch ? wsdr::Receiver::rate_of(_req_rate) / 1e6 : 0)
    << ",\"fallback\":" << (_fallback ? "true" : "false")
    << ",\"kind\":" << (_watch_kind == VideoKind::Hdzero ? "\"hdzero\"" : "\"analog\"")
    << ",\"late_banks\":" << late_banks(rs) << ",\"missing_packets\":" << missing_packets(rs);
  if (_mode == Mode::Watch && _snr_db >= 0) o << ",\"snr_db\":" << _snr_db;
  if (_mode == Mode::Scan) o << ",\"scan_step\":" << _step << ",\"scan_steps\":" << _plan.size();
  if (_survey) o << ",\"survey\":true,\"sweeps\":" << _grid.sweeps();
  if (_mode == Mode::Watch && _watch_kind == VideoKind::Hdzero) {
    // its own decoder: locked is a picture (frames in the last second), not only the timing lock
    const HdzWatch::Stats h = _hdz ? _hdz->stats() : HdzWatch::Stats{};
    const bool on = h.locked && h.fps > 0;
    o << ",\"video\":{\"locked\":" << (on ? "true" : "false") << ",\"lock\":" << (on ? 1 : 0)
      << ",\"std\":" << jstr(*h.mode ? std::string("HDZero ") + h.mode : "HDZero") << ",\"rate\":" << h.rate
      << ",\"unsupported\":" << (h.unsupported ? "true" : "false") << ",\"lost_banks\":" << h.lost
      << ",\"fps\":" << h.fps << ",\"colour\":true,\"evm_db\":" << h.evm_db
      << ",\"frames\":" << h.frames << ",\"frames_dropped\":" << h.dropped << ",\"queue_dropped\":" << h.queue_dropped
      << ",\"gain_db\":" << _hdz_gain_db << ",\"level\":" << _hdz_level << "}";
  } else {
    o << ",\"video\":{\"locked\":" << (locked(_vstats) ? "true" : "false")
      << ",\"holding\":" << (_vstats.holding ? "true" : "false") << ",\"lock\":" << _vstats.lock_recent << ",\"std\":" << jstr(_vstats.std_name) << ",\"fps\":" << _fps
      << ",\"acquisitions\":" << _vstats.acquisitions << ",\"losses\":" << _vstats.losses
      << ",\"rephases\":" << _vstats.rephases << ",\"colour\":" << (_vstats.colour ? "true" : "false");
    if (_mode == Mode::Watch && locked(_vstats) && now_ms() - _vstats_ms < kStatsFreshMs)
      // fixed, to the 0.01 MHz it is good for: near 0 the default format gave 8.55923e-05
      o << ",\"off_mhz\":" << std::fixed << std::setprecision(2)
        << _vstats.sign * (_vstats.tip + kSwingMiddle * (_vstats.blank - _vstats.tip)) << std::defaultfloat
        << std::setprecision(6);
    o << "}";
  }
  o << ",\"test\":" << (_test_result.empty() ? "null" : _test_result);
  o << ",\"pilots\":[";
  const int64_t t = now_ms();
  for (size_t i = 0; i < _pilots.size(); i++) {
    const auto &p = _pilots[i];
    o << (i ? "," : "") << "{\"mhz\":" << p.mhz << ",\"name\":" << jstr(p.name) << ",\"std\":" << jstr(p.std_name)
      << ",\"snr\":" << p.snr_db << ",\"age_s\":" << (t - p.seen_ms) / 1000;
    if (!p.digital.empty()) o << ",\"digital\":" << jstr(p.digital) << ",\"bw\":" << p.bw_mhz;
    o << "}";
  }
  o << "]}";
  return o.str();
}

}  // namespace fpv
