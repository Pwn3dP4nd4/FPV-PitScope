// SPDX-License-Identifier: GPL-2.0-only
#include "hdz_watch.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>

#include "band.h"  // fpvDROID native/dsp/hdz
#include "hdz.h"
#include "log.h"

namespace fpv {

namespace {
// Blocks received badly keep the picture before for a frame or two instead of flashing (blocks.h Hide): the limit
// fpvDROID's app uses. MEASURED on a real VTX (R1, 2026-12-22): 21 blocks a picture jump, against 136 without it.
constexpr float kHide = 64;

std::unique_ptr<hdz::Decoder> make_decoder(double offset_hz, hdz::Band band) {
  hdz::Decoder::Options o;
  o.offset_hz = offset_hz;
  o.band = band;
  o.hide = kHide;
  o.dc_corner_hz = hdz::kDcCornerHz;
  return std::make_unique<hdz::Decoder>(o);
}

// fpvDROID draws the OSD as a layer of the goggles' 1280 x 720 screen (osd_draw.h) for a GPU to stretch over the
// picture. The pictures here are shown as they come, so the layer goes into them: as tall as the picture, squeezed to
// its width, each pixel of the picture taking the layer's pixel under its middle where that one is not clear (as
// fpvDROID's OsdPainter::draw did before 84bc675).
class OsdOnPicture {
 public:
  void draw(const kp::OsdPainter &painter, const hdz::Osd &osd, uint8_t *rgbx, int w, int h) {
    const std::shared_ptr<const kp::PictureLayer> layer = _layer.update(painter, osd);
    if (!layer || w <= 0 || h <= 0) return;
    follow(layer);
    if (_cols.size() != size_t(w)) {
      _cols.resize(w);
      for (int x = 0; x < w; x++) _cols[x] = std::min(_lw - 1, int((x + 0.5f) * _lw / w));
    }
    for (int y = 0; y < h; y++) {
      const int ly = std::min(_lh - 1, int((y + 0.5f) * _lh / h));
      if (!_inked[ly]) continue;
      const uint8_t *src = &_px[size_t(ly) * _lw * 4];
      uint8_t *dst = rgbx + size_t(y) * w * 4;
      for (int x = 0; x < w; x++) {
        const uint8_t *p = src + size_t(_cols[x]) * 4;
        if (p[3]) std::memcpy(dst + size_t(x) * 4, p, 4);  // (each pixel of the layer is clear or opaque)
      }
    }
  }

 private:
  // _px brought up to the layer's lines that changed
  void follow(const std::shared_ptr<const kp::PictureLayer> &layer) {
    if (layer != _seen_layer) {  // another layer (another grid or font): all of it
      _seen_layer = layer;
      _seen = 0;
      _lw = layer->width, _lh = layer->height;
      _px.assign(size_t(_lw) * _lh * 4, 0);
      _inked.assign(_lh, 0);
      _cols.clear();
    }
    const size_t line = size_t(_lw) * 4;
    layer->changes(_seen, [&](int lo, int hi, const uint8_t *px) {
      std::memcpy(&_px[lo * line], px, (hi - lo) * line);
      for (int y = lo; y < hi; y++) {
        const uint8_t *l = &_px[y * line];
        _inked[y] = std::any_of(l, l + line, [](uint8_t b) { return b != 0; });
      }
    });
  }

  kp::OsdLayer _layer;
  std::shared_ptr<const kp::PictureLayer> _seen_layer;
  uint64_t _seen = 0;
  int _lw = 0, _lh = 0;
  std::vector<uint8_t> _px;     // the layer's pixels
  std::vector<uint8_t> _inked;  // the layer's lines with anything on them: the others are left out
  std::vector<int> _cols;       // the layer's column under each column of the picture
};
}  // namespace

HdzWatch::HdzWatch(kp::FrameSink frames, const kp::OsdPainter &osd)
    : _frames(std::move(frames)), _osd(osd), _thread([this] { loop(); }) {}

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

void HdzWatch::push(const std::complex<float> *iq, size_t n, uint64_t missing) {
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
    _st.lost += missing;
    _q.push_back(Block{std::move(v), _run, missing * n});
    if (_q.size() > kMaxQueue) {  // behind: drop the oldest, never wait
      Block &oldest = _q.front(), &next = _q[1];
      next.lost += oldest.lost + oldest.iq.size() / 2;
      _pool.push_back(std::move(oldest.iq));
      _q.pop_front();
      _st.queue_dropped++;
    }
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
  double offset_hz = 0;
  hdz::Band band = hdz::Band::Wide;
  hdz::BandProbe probe;
  std::vector<uint8_t> shown;  // the picture with its OSD: the decoder goes on from its own, without it
  OsdOnPicture osd;
  uint64_t run = ~0ull, frames = 0, frames_at_t0 = 0;
  auto t0 = clk::now();
  const hdz::Decoder::FrameFn on_frame = [&](const uint8_t *rgbx, const hdz::Mode &mode) {
    frames++;
    shown.assign(rgbx, rgbx + size_t(mode.w) * mode.h * 4);
    osd.draw(_osd, dec->osd(), shown.data(), mode.w, mode.h);
    _frames(kp::Frame{shown.data(), mode.w, mode.h, 0, mode.h});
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
    const bool fresh = b.run != run;
    if (fresh) offset_hz = _offset_hz;
    l.unlock();
    if (fresh) {  // the first bank of this run: a decoder for its offset, in the usual band
      run = b.run;
      band = hdz::Band::Wide;
      probe = {};
      dec = make_decoder(offset_hz, band);
      frames = frames_at_t0 = 0;
      t0 = clk::now();
    } else if (b.lost && b.lost <= hdz::kLostMost) {  // a longer hole: the decoder finds the symbols again by itself
      dec->lost(b.lost, on_frame);
    }
    const size_t pairs = b.iq.size() / 2;
    dec->push(b.iq.data(), pairs, on_frame);
    const hdz::Status s = dec->status();
    if (s.locked) probe.locked();
    else if (const hdz::Band seen = probe.push(band, b.iq.data(), nullptr, pairs); seen != band) {
      KP_LOGI("radio: HDZero in the %s band", hdz::band_name(seen));
      band = seen;
      dec = make_decoder(offset_hz, band);
    }
    const hdz::StatusMode *undecoded = hdz::undecoded_mode(dec->osd());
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
    _st.unsupported = undecoded != nullptr;
    _st.mode = undecoded ? undecoded->name : frames ? s.mode->name : "";
    _st.rate = undecoded || !frames ? 0 : s.mode->fps();
    if (dt >= 1) {
      _st.fps = static_cast<float>((frames - frames_at_t0) / dt);
      frames_at_t0 = frames;
      t0 = now;
    }
  }
}

}  // namespace fpv
