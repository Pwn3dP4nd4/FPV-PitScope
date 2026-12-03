// SPDX-License-Identifier: GPL-2.0-only
#include "hdz_watch.h"

#include <chrono>
#include <memory>

#include "hdz.h"  // kepyur native/dsp/hdz

namespace fpv {

HdzWatch::HdzWatch(kp::FrameSink frames) : _frames(std::move(frames)), _thread([this] { loop(); }) {}

HdzWatch::~HdzWatch() {
  {
    std::lock_guard<std::mutex> l(_m);
    _quit = true;
  }
  _cv.notify_all();
  _thread.join();
}

void HdzWatch::restart(double offset_hz) {
  {
    std::lock_guard<std::mutex> l(_m);
    _run++;
    _offset_hz = offset_hz;
    for (auto &b : _q) _pool.push_back(std::move(b.iq));
    _q.clear();
    _st = Stats{};
  }
  _cv.notify_all();
}

void HdzWatch::push(const std::complex<float> *iq, size_t n) {
  std::vector<int16_t> v;
  {
    std::lock_guard<std::mutex> l(_m);
    if (!_pool.empty()) {
      v = std::move(_pool.back());
      _pool.pop_back();
    }
  }
  v.resize(2 * n);
  for (size_t i = 0; i < n; i++) {  // the decoder was checked on .cs16 recordings: the LA value x 16
    v[2 * i] = static_cast<int16_t>(iq[i].real() * 16);
    v[2 * i + 1] = static_cast<int16_t>(iq[i].imag() * 16);
  }
  {
    std::lock_guard<std::mutex> l(_m);
    if (_q.size() >= kMaxQueue) {  // behind: drop the oldest (the decoder locks again), never wait
      _pool.push_back(std::move(_q.front().iq));
      _q.pop_front();
      _st.queue_dropped++;
    }
    _q.push_back(Block{std::move(v), _run});
  }
  _cv.notify_one();
}

HdzWatch::Stats HdzWatch::stats() const {
  std::lock_guard<std::mutex> l(_m);
  return _st;
}

void HdzWatch::loop() {
  using clk = std::chrono::steady_clock;
  std::unique_ptr<hdz::Decoder> dec;
  uint64_t run = ~0ull, frames = 0, frames_at_t0 = 0;
  auto t0 = clk::now();
  const hdz::Decoder::FrameFn on_frame = [&](const uint8_t *rgbx) {
    frames++;
    _frames(kp::Frame{rgbx, kWidth, kHeight, nullptr});
  };
  std::unique_lock<std::mutex> l(_m);
  for (;;) {
    _cv.wait(l, [&] { return _quit || !_q.empty(); });
    if (_quit) return;
    Block b = std::move(_q.front());
    _q.pop_front();
    if (b.run != _run) {  // queued before a restart()
      _pool.push_back(std::move(b.iq));
      continue;
    }
    if (b.run != run) {  // the first bank of this run: a fresh decoder for its offset
      run = b.run;
      hdz::Decoder::Options o;
      o.offset_hz = _offset_hz;
      l.unlock();
      dec = std::make_unique<hdz::Decoder>(o);
      frames = frames_at_t0 = 0;
      t0 = clk::now();
      l.lock();
    }
    l.unlock();
    dec->push(b.iq.data(), b.iq.size() / 2, on_frame);
    const hdz::Status s = dec->status();
    const auto now = clk::now();
    const double dt = std::chrono::duration<double>(now - t0).count();
    l.lock();
    _pool.push_back(std::move(b.iq));
    if (run != _run) continue;  // restarted while decoding: these numbers are of the run before
    _st.decoded++;
    _st.locked = s.locked;
    _st.evm_db = s.evm_db;
    _st.frames = frames;
    _st.dropped = s.dropped;
    if (dt >= 1) {
      _st.fps = static_cast<float>((frames - frames_at_t0) / dt);
      frames_at_t0 = frames;
      t0 = now;
    }
  }
}

}  // namespace fpv
