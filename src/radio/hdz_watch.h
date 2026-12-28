// SPDX-License-Identifier: GPL-2.0-only
// fpv::HdzWatch: HDZero video while fpv::Radio watches a channel, with fpvDROID's decoder (native/dsp/hdz,
// https://github.com/Auburn/fpvDROID, GPL-2.0, from kepyur's): 40 MS/s IQ of an HDZero VTX in, RGBX frames of the
// VTX's mode out (960 x 720 at 60 fps, 720 x 536 at 90 or 60, 1440 x 1080 at 30), with the goggles' OSD drawn on them.
//
// The DSP thread pushes each bank and never waits: the samples are copied into a bounded queue and a thread of its own
// decodes them. If that thread falls behind, the oldest bank is dropped (counted). The decoder is told of the banks
// lost, here or by the stream, and keeps its place over a short hole. One thread decodes about 1.7 x real time on a
// Ryzen 7 3800X (MEASURED 2026-12-22, antenna A of a real VTX on R1); fpvDROID splits it over five for phones.
//
// Pure of hardware: test/hdz_watch_test.cpp feeds it noise, a synthetic transmitter and, given one, a real recording.
#pragma once
#include <complex>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "osd_draw.h"  // kp::OsdPainter (fpvDROID native/dsp/hdz)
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

  // frames: called on the decoder's thread with each picture (valid during the call only)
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

  struct Block {
    std::vector<int16_t> iq;  // I, Q as the decoder reads them: the LA value x 16
    uint64_t run;             // restart() it belongs to
    uint64_t lost;            // samples lost just before it
  };
  void loop();

  kp::FrameSink _frames;
  const kp::OsdPainter &_osd;
  mutable std::mutex _m;  // everything below
  std::condition_variable _cv;
  std::deque<Block> _q;
  std::vector<std::vector<int16_t>> _pool;
  uint64_t _run = 0;  // bumped by restart()
  double _offset_hz = 0;
  bool _quit = false;
  Stats _st;
  std::thread _thread;  // last: it starts once the rest is built
};

}  // namespace fpv
