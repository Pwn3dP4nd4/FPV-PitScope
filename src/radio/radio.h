// SPDX-License-Identifier: GPL-2.0-only
// fpv::Radio, derived from kepyur's native/radio/radio.h (https://github.com/gilankpam/kepyur, GPL-2.0): see radio.cpp.
// One RTL8812BU (wifi-sdr Receiver) + a DSP thread. Modes:
//   scan   - sweep the analog FPV bands at 40 MS/s, list pilots (humps that pass a sync check)
//   watch  - tune to one pilot and decode its video (frames to the FrameSink): analog, or HDZero (src/radio/hdz_watch.h)
//   test   - stream at a given rate and only count banks (USB/controller soak, no DSP)
// The Receiver's sink only copies banks into a queue (wifi-sdr rule); everything else runs on the DSP thread.
#pragma once
#include "survey.h"
#include <map>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "dc_restore.h"
#include "osd_draw.h"
#include "spectrum.h"
#include "video.h"

namespace wsdr {
class Receiver;
}
namespace kpx {
class DigitalScan;  // src/kp_ext/digital_scan.h
}
namespace fpv {

class HdzGain;  // hdz_gain.h

// fpvDROID native/dsp types this interface uses
using kp::cf;
using kp::DecoderStats;
using kp::Frame;
using kp::FrameSink;
using kp::FrontEnd;
using kp::Hump;
using kp::PictureOpts;
using kp::Psd;

struct Pilot {
  double mhz = 0;        // measured carrier
  std::string name;      // nearest standard channel ("R4"), "" if none
  std::string std_name;  // NTSC / PAL
  float snr_db = 0;
  float lock = 0;
  int64_t seen_ms = 0;   // steady-clock ms of the last scan that saw it
  // a digital signal, not decoded: kpx::kind_code() ("hdzero", "hdzero_narrow", "dji", "digital"); "" = analog video
  std::string digital;
  float bw_mhz = 0;      // occupied width of a digital signal
};

// A picture of an analog pilot from a survey's video sync check (set_survey_shots): the last field the check decoded
struct SurveyShot {
  double mhz = 0;        // the pilot's carrier
  float snr_db = 0;      // its hump's SNR in that step (Pilot::snr_db)
  int64_t t_ms = 0;      // steady-clock ms when it was taken
  int width = 0, height = 0;
  std::vector<uint8_t> rgbx;  // R, G, B, 0xff per pixel (kp::Frame)
};


// What watch() decodes. HDZero is always watched at 40 MS/s (its ~27 MHz do not fit in 20), with a fixed gain
// (HdzGain when it is automatic). At 40 MS/s wifi-sdr hands on late banks and missing packets (StreamCfg::late_ok_us).
enum class VideoKind { Analog, Hdzero };

class HdzWatch;  // src/radio/hdz_watch.h

class Radio {
public:
  explicit Radio(FrameSink frames);
  ~Radio();
  Radio(const Radio &) = delete;
  Radio &operator=(const Radio &) = delete;

  // fd >= 0: the adapter behind this usbfs fd (Android); fd < 0: the first 8812BU on the bus (desktop).
  // Blocking (~5 s chip bring-up). Throws std::exception with a user-presentable message.
  void open(int fd);
  void close();
  bool is_open() const;
  bool superspeed() const;

  // Then watch prefer_hz if found (or, with nothing found, anyway), else the previous pilot again, else the
  // strongest found. prefer_hz 0: the pilot being watched.
  void scan(double prefer_hz = 0);
  // Step centres for scan() in Hz (40 MS/s, +-16.5 MHz each); empty (the default) = the full plan. Takes
  // effect on the next scan().
  void set_scan_plan(std::vector<double> centres_hz);
  // Also list digital signals (HDZero...) found by scan(); off by default. Takes effect on the next scan().
  void set_digital_scan(bool on);
  // Channel survey: sweep the scan plan (set_scan_plan) over and over, listing pilots (digital ones too) and
  // accumulating the spectrum (survey_spectrum) until another mode is set. Never tunes to a pilot.
  // lo_hz..hi_hz (0: the 5.8 GHz default grid): the band the spectrum covers; the first and last steps measure out
  // to its edges (up to +-fs/2 of their centre). spectrum_only: no video or digital checks, no pilots (2.4 GHz).
  void survey(double lo_hz = 0, double hi_hz = 0, bool spectrum_only = false);
  // Survey: seconds in the sliding average (src/radio/survey.h); applies at once, data kept
  void set_survey_memory(double seconds);
  std::vector<SurveyBin> survey_spectrum(int *sweeps = nullptr);
  // Survey: is the receiver overloaded? floor_db: SurveyGrid::floor_db over the steps at the survey's gain (0 = not
  // known yet); clipping_mhz: centres of the steps measured with less gain because a strong signal close by clips
  // the ADC (weak signals there may not show)
  struct SurveyHealth {
    double floor_db = 0;
    std::vector<double> clipping_mhz;
  };
  SurveyHealth survey_health() const;
  // Survey: also keep a picture of the analog pilots inside these bands (MHz, lo..hi: the pinned channels of a race)
  // each time their video is checked (survey_shots). Empty (the default): none. Only those steps capture longer
  // (kShotCapture) and only those pilots are decoded a second time, for the picture. Takes effect on the next check.
  void set_survey_shots(std::vector<std::pair<double, double>> bands_mhz);
  // The latest picture of each analog pilot still listed, taken after since_ms (steady-clock ms)
  std::vector<SurveyShot> survey_shots(int64_t since_ms = 0);
  void watch(double hz, VideoKind kind = VideoKind::Analog);
  void stream_test(int rate_sel, double seconds);
  void idle();
  // Debug: the rate watch uses (1 = 40 MS/s, the default; 2 = 20 MS/s); takes effect on the next watch().
  // Also clears a 20 MS/s fallback.
  void set_watch_rate(int rate_sel);
  // The fastest rate the link carries without gaps (1 = 40 MS/s, the default; 2 = 20 MS/s); call it before open().
  // Measured in Chrome on Windows (WebUSB, 2026-12-24): 40 MS/s loses ~40 % of the banks, 20 runs clean. At 20 the
  // survey and scan() take the spectrum one bank at a time and check each candidate in a capture of its own, centred on
  // it; the digital scan has no timing, so it lists no DJI. HDZero still streams at 40.
  void set_max_rate(int rate_sel);
  // Debug: gain for the next tune: < 0 = the chip's AGC, else fixed gain in dB (CCA off, IGI pinned).
  void set_gain(double db);
  // How analog video is drawn (PictureOpts: comb, noise filter...), taken at the next watch(). All off by default.
  void set_picture(const PictureOpts &p);
  // The font HDZero's OSD is drawn with (kp::OsdPainter: 0xAARRGGBB pixels, 16 x 32 glyphs of 24 x 36). Without one,
  // no OSD. False: too small. Any time.
  bool set_osd_font(const uint32_t *argb, int w, int h) { return _osd.set_font(argb, w, h); }
  // Debug: save the next `seconds` of watched IQ as PREFIX.cs16 + PREFIX.json (kp_replay reads them).
  void record(double seconds, const std::string &prefix);

  std::string status_json();   // for the UI (polled)
  std::vector<Pilot> pilots();

private:
  enum class Mode { Idle, Scan, Watch, Test };
  struct Bank {
    std::vector<uint8_t> data;
    uint64_t seq;
    uint32_t gen;
    double fs, centre_hz, shift_hz;
    bool gapped = false;  // wsdr::BankMeta::gapped: not contiguous with the bank before (survey)
  };
  bool gapped_pass() const;  // (under _m) the current step is taken one bank at a time (SurveyPass::Gapped)
  void set_mode(Mode m);  // (under _m) another order: the DSP thread starts it, and the video stats begin anew
  void dsp_loop();
  // ---- dsp_loop(), in parts ----
  enum class Got { Bank, Nothing, Stopped };  // Nothing: no bank in 200 ms; Stopped: the receiver stopped
  Got next_bank(Bank &b);
  void start_watch();  // a new mode: set the radio up for it
  void start_scan();
  void start_test();
  void account_load(std::chrono::steady_clock::time_point t0);  // the DSP thread's load, every second
  void decode_loop();
  void on_bank(const uint8_t *b, size_t n, uint64_t seq, uint32_t gen, double fs, double centre, double shift,
               bool gapped);
  void tune(double hz, int rate_sel, bool hdzero = false);
  void handle_watch(Bank &b);
  void handle_watch_hdz(Bank &b);  // HDZero (_cur_kind)
  void hdz_gain();                 // HDZero: the gain follows the level (HdzGain), every kHdzGainBanks
  bool watch_fault(double hz);
  void measure_snr(const std::vector<cf> &iq, double fs);
  void record_bank(const Bank &b);
  void abort_record(const char *why);
  void handle_scan(Bank &b);
  // ---- handle_scan(), in parts (DSP thread) ----
  // The step's samples: after a retune, kSettleBanks banks are dropped while the chip settles; then contiguous
  // banks up to what _phase needs (a gap starts the capture over). true: the capture is complete
  bool capture(const Bank &b);
  // What the spectrum step reads of the survey, in one lock
  struct SurveyView {
    bool survey = false, spectrum_only = false;
    bool gapped = false;  // gapped_pass()
    std::vector<std::pair<double, double>> shots;  // set_survey_shots (survey only)
    double floor_hint = 0, gain = 0, grid_lo = 0, lo = 0, hi = 0;
    int max_rate = 1;  // set_max_rate
  };
  SurveyView survey_view(double req) const;
  // The step's spectrum (the first kPsdSpan): its candidates (humps), the survey's measure and the digital scan.
  // true: the step is done now; false: it goes on (a sync check of its candidates, or the same step again streaming)
  bool spectrum_step(double req);
  // measure and merge into _grid. true: it clips, not counted; its gain is lowered for the next time
  bool survey_step(const std::vector<cf> &x, double req, const SurveyView &sv);
  void skip_known_humps();  // survey: humps checked in the last few sweeps, not again
  // where the step's humps (_humps) are, MHz; found_only: not the ones add_pinned_humps put where nothing was seen
  std::vector<double> hump_mhz(bool found_only = false) const;
  void keep_pilots_at(const std::vector<double> &mhz);  // (under _m) analog pilots there are still there: seen now
  void add_pinned_humps(const std::vector<float> &psd_db, double req);  // a pinned pilot's channel, hump or not
  void handle_test(Bank &b);
  void scan_step_done(bool measured = true);  // measured: the step's spectrum was taken (skip_step)
  void start_narrow_check();  // SurveyPass::NarrowRecheck: the next of _to_check
  void skip_step(double req);  // the stream keeps restarting in this step (kStepRestarts): on without it
  // ---- scan_step_done(), in parts ----
  struct SurveyKnown;
  // The capture's humps (measured from centre) with video, into _step_found; recheck: also what each check found
  // (survey); with _step_shots, also a picture of each one with video inside _step_bands (set_survey_shots)
  void check_humps(double centre, double fs, bool recheck);
  void add_digital_pilots();  // the digital scan's, for the step whose spectrum was taken last (_spectrum_centre)
  bool wants_shot(double mhz) const;  // inside _step_bands
  // (under _m) into _survey_known and _pilots; survey: an analog pilot's sideband copy is dropped
  void merge_pilots(std::vector<SurveyKnown> &checked, const std::vector<Pilot> &found);
  void merge_shots(std::vector<SurveyShot> &shots);  // (under _m) into _shots, the latest per pilot
  void end_sweep();  // (under _m) survey: the sweep is over; pilots not seen for a while are gone
  void end_scan();   // (under _m) scan: watch the pilot it found (or the one before), or go idle
  void add_cut_steps(const std::vector<float> &psd_db);
  void unpack(const Bank &b, std::vector<cf> &out);

  FrameSink _frames;
  std::unique_ptr<wsdr::Receiver> _rx;
  mutable std::mutex _m;  // mode, pilots, status fields below
  Mode _mode = Mode::Idle;
  uint64_t _mode_epoch = 0;  // bumped on every mode change; the DSP thread restarts its state
  double _watch_hz = 0, _req_hz = 0;
  VideoKind _watch_kind = VideoKind::Analog;  // of _watch_hz: what is there (end_scan)
  int _req_rate = 1;
  int _watch_rate = 1;
  int _max_rate = 1;  // set_max_rate()
  bool _fallback = false;  // 40 MS/s kept faulting during a watch: watch at 20 MS/s until open() / set_watch_rate()
  double _gain_db = -1;
  PictureOpts _picture;
  PictureOpts _watch_picture;  // _picture as of the current watch (DSP thread only)
  // recording (DSP thread writes; the request is under _m)
  double _rec_req_s = 0;
  std::string _rec_req_prefix;
  FILE *_rec = nullptr;
  std::string _rec_prefix;
  uint64_t _rec_left = 0, _rec_samples = 0;
  double _rec_fs = 0, _rec_centre = 0, _rec_shift = 0;
  // stream gaps while recording: sample index in the file after each one
  uint64_t _rec_seq = 0;
  uint32_t _rec_gen = 0;
  std::vector<uint64_t> _rec_gaps;
  std::vector<Pilot> _pilots;
  bool _superspeed = false, _open = false;
  std::string _chip;

  // bank queue
  std::mutex _qm;
  std::condition_variable _qcv;
  std::deque<Bank> _q;
  std::vector<std::vector<uint8_t>> _pool;
  size_t _qcap = 512;  // 100 ms at 40 MS/s
  std::atomic<uint64_t> _banks{0}, _dropped{0};

  std::thread _dsp;
  std::atomic<bool> _stop{false};

  // decode thread: watch mode runs demod on the DSP thread and the video decoder here (two cores)
  struct DBlock {
    std::shared_ptr<FrontEnd> fe;
    std::vector<float> d;
    uint64_t lost;   // samples of d's kind lost just before it (FrontEnd::lost)
    uint64_t epoch;  // the _mode_epoch it was watched in: its stats are not a later watch's
  };
  std::thread _decoder;
  std::mutex _dqm;
  std::condition_variable _dqcv;
  std::deque<DBlock> _dq;
  std::vector<std::vector<float>> _dpool;
  std::atomic<uint64_t> _ddropped{0};
  double _dload = 0;

  // HDZero: its decoder (built in open(), idle until a watch feeds it) and its gain
  kp::OsdPainter _osd;  // (_hdz reads it: it goes after)
  std::unique_ptr<HdzWatch> _hdz;
  std::unique_ptr<HdzGain> _hdz_gc;      // only with automatic gain (DSP thread)
  double _hdz_shift = NAN;                   // the decoder's offset (DSP thread); NAN: restart it
  double _hdz_power = 0;                     // level of the banks so far (DSP thread)
  int _hdz_banks = 0;
  double _hdz_level = 0, _hdz_gain_db = 0;   // for status (under _m)

  // DSP-thread state
  VideoKind _cur_kind = VideoKind::Analog;  // of the current watch
  uint64_t _epoch_seen = ~0ull;
  bool mode_changed() const { return _mode_epoch != _epoch_seen; }  // (under _m) an order not started yet
  std::shared_ptr<FrontEnd> _fe;
  uint32_t _fe_gen = ~0u;
  uint64_t _fe_seq = 0;                // the last bank watched, for the ones lost before the next
  uint64_t banks_lost(const Bank &b);  // of the watched stream, just before b; to be asked once for each bank
  kp::DcRestore _dc;                   // the chip's DC filter undone, ahead of the analog decoder
  std::deque<int64_t> _watch_faults;  // ms of the stream restarts seen in this watch at 40 MS/s
  // live SNR of the watched carrier: a spectrum of kPsdSpan of IQ every kSnrEveryMs
  std::unique_ptr<Psd> _snr_psd;
  size_t _snr_have = 0, _snr_need = 0;
  int64_t _snr_t_ms = 0;
  float _snr_db = -1;  // < 0: none yet (under _m)
  double _fe_fs = 0, _fe_shift = 0;
  std::vector<cf> _iq;
  // scan: only the DSP thread writes them, under _m (status_json() reads them); it reads them without it
  std::vector<double> _plan;
  size_t _step = 0;
  // What the scan does with the banks of the current step
  enum class StepPhase {
    Retuned,    // just retuned: the next bank starts the step
    Settling,   // dropping _settle more banks while the chip settles
    Spectrum,   // capturing kPsdSpan for the spectrum
    SyncCheck,  // the spectrum has candidates: capturing kCapture (kShotCapture) for the video sync check
  };
  StepPhase _phase = StepPhase::Retuned;
  int _settle = 0;
  int _step_restarts = 0;  // stream restarts while taking the current step
  // the step was just retuned only to lower its gain: banks from before (same frequency, gapped too) may still come, so
  // the restart after them is its own, not a fault. wifi-sdr may also change the gain without one (Receiver::live_gain)
  bool _gain_retune = false;
  uint64_t _cap_last_seq = 0;
  uint32_t _cap_gen = 0;  // the stream run (BankMeta::gen) of the step's samples
  std::vector<std::complex<int16_t>> _cap;
  double _cap_centre = 0, _cap_fs = 0;
  double _spectrum_centre = 0;  // _cap_centre of the last spectrum (NarrowRecheck then captures elsewhere)
  std::vector<Hump> _humps;  // this step's candidates (from the first kPsdSpan of the capture)  // hardware centre of the capture (humps are measured from it)
  std::vector<double> _gapped_mhz;  // survey: the step's humps in its gapped pass, MHz (for skip_step)
  double _resume_hz = 0;
  std::vector<double> _cut_steps;  // extra steps this scan added for signals cut by a step's edge (add_cut_steps)
  std::vector<std::pair<double, double>> _whole_spans;  // Hz: humps seen whole in this scan (they need no extra step)
  int64_t _scan_start_ms = 0;      // when this scan began: a pilot seen before it is not "still there"
  std::vector<double> _scan_plan_override;     // set_scan_plan() (under _m)
  std::unique_ptr<kpx::DigitalScan> _digital;  // digital signals in this scan, or null
  bool _digital_on = false;                    // set_digital_scan() (under _m)
  // survey (accumulators under _m)
  bool _survey = false;
  bool _survey_spectrum_only = false;   // survey(): only the spectrum (under _m)
  double _survey_lo = 0, _survey_hi = 0;  // survey(): the band (Hz; 0 = the default grid) (under _m)
  SurveyGrid _grid;
  // how this step is taken (DSP thread; tune() reads it): in a survey, and in a scan when the link does not carry
  // 40 MS/s; any other scan stays in Gapped but streams. Gapped: one bank at a time, for the spectrum;
  // Recheck: again streaming, to check its candidates; DigitalRecheck: again streaming only for the digital scan's
  // timing (no new humps); NarrowRecheck: the link does not carry 40 MS/s (set_max_rate): each candidate streaming at
  // that rate, centred on it (_to_check), as a slower rate does not cover the step
  enum class SurveyPass { Gapped, Recheck, DigitalRecheck, NarrowRecheck };
  SurveyPass _pass = SurveyPass::Gapped;
  std::map<long, double> _survey_gain;  // gapped steps: gain per step (kHz -> dB), lowered where it clips (under _m)
  struct SurveyKnown {  // survey: a hump already checked (video or not), not checked again for a few sweeps
    double mhz;
    bool video;
    int sweep;
  };
  std::vector<SurveyKnown> _survey_known;  // (under _m)
  struct StepFound {  // what the checks of the current step found (DSP thread)
    std::vector<SurveyKnown> checked;
    std::vector<Pilot> pilots;
    std::vector<SurveyShot> shots;
  };
  StepFound _step_found;
  struct Candidate {
    double hz;
    Hump hump;  // as the gapped pass saw it
  };
  std::vector<Candidate> _to_check;  // NarrowRecheck: the last one is being checked
  std::vector<std::pair<double, double>> _shots_bands;  // set_survey_shots (under _m)
  std::vector<SurveyShot> _shots;          // survey: the latest picture of each pilot (under _m)
  // this step's sync check also takes pictures: a hump inside one of _step_bands (kShotCapture; DSP thread)
  bool _step_shots = false;
  std::vector<std::pair<double, double>> _step_bands;
  // the longer capture of this step was cut after kCapture: it is taken again with kCapture (DSP thread)
  bool _long_failed = false;
  void long_cut();  // capture(): the capture is cut (restart or gap) now
  double survey_gain(double hz) const;     // (under _m)
  int64_t _sweep_start_ms = 0, _sweep_ms = 0;  // survey: how long a sweep takes
  // test
  uint64_t _test_banks = 0, _test_gaps = 0, _test_last_seq = 0, _test_runs = 0;
  uint32_t _test_gen = 0;
  int64_t _test_t0_ms = 0, _test_end_ms = 0;
  double _test_fs = 0;
  std::string _test_result;
  // load
  double _busy_s = 0, _load = 0;
  int64_t _load_t0_ms = 0;
  uint64_t _status_ticks = 0;
  // video stats for status
  DecoderStats _vstats;
  int64_t _vstats_ms = 0;  // when _vstats was taken: with the stream stalled it stays as it was
  uint64_t _frames_at_last = 0;
  int64_t _fps_t0_ms = 0;
  float _fps = 0;
};

int64_t now_ms();

}  // namespace fpv
