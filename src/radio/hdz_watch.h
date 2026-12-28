// SPDX-License-Identifier: GPL-2.0-only
// fpv::HdzWatch: HDZero video while fpv::Radio watches a channel, with fpvDROID's decoder (native/dsp/hdz,
// https://github.com/Auburn/fpvDROID, GPL-2.0, from kepyur's): 40 MS/s IQ of an HDZero VTX in, RGBX frames of the
// VTX's mode out (960 x 720 at 60 fps, 720 x 536 at 90 or 60, 1440 x 1080 at 30), with the goggles' OSD drawn on them.
//
// The DSP thread pushes each bank and never waits: the samples are copied into a bounded queue, and two threads of its
// own decode them, as fpvDROID's radio does (native/radio/hdz_watch.h, which splits it over up to five for phones):
//   front-end thread  the band's probe, the resampler and the symbols' sync (hdz::FrontEnd::push_sync)
//   picture thread    the equalizer and the data link (FrontEnd::equalize), the picture's blocks, the OSD, the frames
// A thread that falls behind loses its oldest entry (counted in queue_dropped): a bank, which the front end is told of
// as lost and keeps its place over, or a batch of symbols, which the equalizer is told are missing. One thread did not
// keep up with fpvDROID 69af0a6's decoder: MEASURED 2026-12-28 with a real VTX at 720p60, 52-55 fps and the queue
// dropping ~80 banks a second (the same on the decoder of a03c0bb: 60 fps, none dropped).
//
// Pure of hardware: test/hdz_watch_test.cpp feeds it noise, a synthetic transmitter and, given one, a real recording.
#pragma once
#include <complex>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "frontend.h"  // hdz::FrontEnd (fpvDROID native/dsp/hdz)
#include "osd_draw.h"  // kp::OsdPainter
#include "video.h"  // kp::Frame, kp::FrameSink

namespace fpv {

class HdzWatch {
 public:
  struct Stats {
    bool locked = false;    // the decoder's timing lock (frames may still be missing: see fps)
    double evm_db = 0;      // constellation error, more negative is better (about -24 dB on a clean signal)
    float fps = 0;          // frames delivered in the last second
    uint64_t frames = 0;    // delivered since the last restart()
    uint64_t dropped = 0;   // frames the decoder dropped (received in part)
    uint64_t decoded = 0;   // banks decoded since the last restart()
    uint64_t queue_dropped = 0;  // banks dropped because the decoder fell behind, since the last restart()
    uint64_t lost = 0;       // banks the stream lost (push), since the last restart()
    const char *mode = "";   // the VTX's video mode ("720p60"): the frames' or, unsupported, the one it says it is in
    double rate = 0;         // that mode's frames per second; 0: not known
    bool unsupported = false;  // the VTX says it is in a mode the decoder does not take: no pictures
  };

  // frames: called on the picture thread with each picture (valid during the call only)
  // osd: draws the OSD on them; without a font, none is drawn. It must outlive this object.
  HdzWatch(kp::FrameSink frames, const kp::OsdPainter &osd);
  ~HdzWatch();
  HdzWatch(const HdzWatch &) = delete;
  HdzWatch &operator=(const HdzWatch &) = delete;

  // A new watch, or the carrier moved in the samples: a fresh decoder. offset_hz: where the carrier sits in them
  // (fpv::Radio: the bank's shift_hz). What is still queued is dropped.
  void restart(double offset_hz);
  // DSP thread: one bank, the LA values as fpv::Radio::unpack gives them (12-bit). Copied; never waits.
  // missing: banks the stream lost just before this one.
  void push(const std::complex<float> *iq, size_t n, uint64_t missing = 0);
  Stats stats() const;

 private:
  // the queue holds about 100 ms at 40 MS/s (banks of 8192 samples)
  static constexpr size_t kMaxQueue = 512;

  // and the picture thread's, about 50 ms of symbols (batches of one bank each)
  static constexpr size_t kMaxBatches = 256;

  struct Block {
    std::vector<int16_t> iq;  // I, Q as the decoder reads them: the LA value x 16
    uint64_t run;             // restart() it belongs to
    uint64_t lost;            // samples lost just before it
  };
  // One bank's symbols, from the front end to the picture thread (empty: the bank had none to give)
  struct Batch {
    std::shared_ptr<hdz::FrontEnd> fe;  // the front end that made them: their equalizer
    std::vector<hdz::EqIn> syms;
    uint64_t run;
    bool gap = false;  // batches before it were dropped: symbols are missing
  };
  // What the front end knows of the signal, for stats() (its thread's: FrontEnd::status)
  struct Signal {
    bool locked = false;
    double evm_db = 0;
    uint64_t dropped = 0;
    const hdz::Mode *mode = nullptr;
  };
  void frontend_loop();
  void picture_loop();
  void to_pictures(Batch &&b);  // under _m

  kp::FrameSink _frames;
  const kp::OsdPainter &_osd;
  mutable std::mutex _m;  // everything below
  std::condition_variable _cv, _pcv;  // _q has a bank; _bq has a batch
  std::deque<Block> _q;
  std::vector<std::vector<int16_t>> _pool;
  std::deque<Batch> _bq;
  std::vector<std::vector<hdz::EqIn>> _epool;
  uint64_t _run = 0;  // bumped by restart()
  double _offset_hz = 0;
  bool _quit = false;
  Stats _st;      // what the picture thread counts (stats() adds _sig and _undecoded)
  Signal _sig;
  const hdz::StatusMode *_undecoded = nullptr;  // the mode the VTX says it is in, which the decoder does not take
  std::thread _frontend, _pictures;  // last: they start once the rest is built
};

}  // namespace fpv
