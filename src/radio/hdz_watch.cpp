// SPDX-License-Identifier: GPL-2.0-only
#include "hdz_watch.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>

#include "boost_thread.h"
#include "band.h"  // fpvDROID native/dsp/hdz
#include "blocks.h"
#include "log.h"
#include "resample.h"

namespace fpv {

namespace {
// Blocks received badly keep the picture before for a frame or two instead of flashing (blocks.h Hide, with the cells'
// doubts: FrontEnd::set_doubt). MEASURED on a real VTX (R1, 2026-12-22): 21 blocks a picture jump, against 136 without.
// (Until fpvDROID 84bc675 its limit was set here, 64, the one fpvDROID's app used; now it is the decoder's own.)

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
    : _frames(std::move(frames)), _osd(osd), _frontend([this] { frontend_loop(); }),
      _pictures([this] { picture_loop(); }) {}

HdzWatch::~HdzWatch() {
  {
    std::lock_guard<std::mutex> l(_m);
    _quit = true;
  }
  _cv.notify_all();
  _pcv.notify_all();
  _frontend.join();
  _pictures.join();
}

void HdzWatch::restart(double offset_hz) {
  {
    std::lock_guard<std::mutex> l(_m);
    _run++;
    _offset_hz = offset_hz;
    for (auto &b : _q) _pool.push_back(std::move(b.iq));
    _q.clear();
    for (auto &b : _bq) _epool.push_back(std::move(b.syms));
    _bq.clear();
    _st = Stats{};
    _sig = Signal{};
    _undecoded = nullptr;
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
  Stats st = _st;
  st.locked = _sig.locked;
  st.evm_db = _sig.evm_db;
  st.dropped = _sig.dropped;
  st.unsupported = _undecoded != nullptr;
  const bool known = st.frames && _sig.mode;
  st.mode = _undecoded ? _undecoded->name : known ? _sig.mode->name : "";
  st.rate = _undecoded || !known ? 0 : _sig.mode->fps();
  return st;
}

// The picture thread is behind: its oldest batch goes, and the one after it knows that symbols are missing
void HdzWatch::to_pictures(Batch &&b) {
  _bq.push_back(std::move(b));
  if (_bq.size() > kMaxBatches) {
    Batch &oldest = _bq.front(), &next = _bq[1];
    next.gap = true;
    _epool.push_back(std::move(oldest.syms));
    _bq.pop_front();
    _st.queue_dropped++;
  }
}

void HdzWatch::frontend_loop() {
  boost_thread("hdzero front end");  // as the analog decoder's: measured, without it a busy CPU drops banks
  std::shared_ptr<hdz::FrontEnd> fe;  // shared with the batches the picture thread still holds
  std::unique_ptr<hdz::Resampler> rs;
  hdz::Samples y;
  std::vector<int16_t> stand_in;  // placeholders for lost samples
  uint32_t seed = 0;
  double offset_hz = 0;
  hdz::Band band = hdz::Band::Wide;
  hdz::BandProbe probe;
  uint64_t run = ~0ull;
  const auto make = [&] {  // a fresh front end for offset_hz and band (fed by push_sync: its resampler is rs)
    rs = std::make_unique<hdz::Resampler>(offset_hz, band, hdz::kDcCornerHz);
    fe = std::make_shared<hdz::FrontEnd>(offset_hz, 1, band, hdz::kDcCornerHz);
    fe->set_doubt(true);  // (the equalizer's side, set before it has any batch)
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
    std::vector<hdz::EqIn> syms;
    if (!_epool.empty()) {
      syms = std::move(_epool.back());
      _epool.pop_back();
    }
    l.unlock();
    syms.clear();
    if (fresh) {  // the first bank of this run: a front end for its offset, in the usual band
      run = b.run;
      band = hdz::Band::Wide;
      probe = {};
      make();
    } else if (b.lost && b.lost <= hdz::kLostMost) {  // a longer hole: the front end finds the symbols again by itself
      for (size_t left = b.lost, n; left; left -= n) {  // placeholders in their place, as FrontEnd::push_lost
        n = std::min<size_t>(left, 8192);
        stand_in.resize(2 * n);
        hdz::placeholders(stand_in.data(), stand_in.size(), seed);
        const hdz::LostSpan lost = rs->process(stand_in.data(), n, y, true);
        fe->push_sync(y, syms, nullptr, lost);
      }
    }
    const size_t pairs = b.iq.size() / 2;
    rs->process(b.iq.data(), pairs, y);
    fe->push_sync(y, syms, nullptr, {});
    const hdz::Status s = fe->status();
    std::shared_ptr<hdz::FrontEnd> made = fe;  // (the batch's, though the band below makes another)
    if (s.locked) probe.locked();
    else if (const hdz::Band seen = probe.push(band, b.iq.data(), nullptr, pairs); seen != band) {
      KP_LOGI("radio: HDZero in the %s band", hdz::band_name(seen));
      band = seen;
      make();
    }
    l.lock();
    _pool.push_back(std::move(b.iq));
    if (run != _run) {  // restarted meanwhile: of the run before
      _epool.push_back(std::move(syms));
      continue;
    }
    _sig = Signal{s.locked, s.evm_db, s.dropped, s.mode};
    to_pictures(Batch{std::move(made), std::move(syms), run});
    _pcv.notify_one();
  }
}

void HdzWatch::picture_loop() {
  boost_thread("hdzero pictures");
  using clk = std::chrono::steady_clock;
  std::shared_ptr<hdz::FrontEnd> fe;  // the batch in hand's
  hdz::HideState hidden;              // blocks.h Hide's memory, of the picture in rgbx
  std::vector<uint8_t> rgbx(size_t(hdz::MAX_W) * hdz::MAX_H * 4);
  std::vector<uint8_t> shown;  // the picture with its OSD: the next is decoded over rgbx, without it
  OsdOnPicture osd;
  std::vector<std::vector<hdz::EqIn>> done;  // batches the equalizer gave back
  uint64_t run = ~0ull, frames = 0, frames_at_t0 = 0;
  auto t0 = clk::now();
  // a frame's cells (FrontEnd::FrameFn: always whole, rows 0 to mode.rows) to its picture, as hdz::Decoder does
  const hdz::FrontEnd::FrameFn on_cells = [&](const uint8_t *cells, size_t n, const hdz::Mode &mode, int row0,
                                              int row1) {
    const hdz::Hide hide = hidden.from(mode, row0, row1);
    hdz::decode_rows(mode, cells, n, rgbx.data() + size_t(8 * row0) * mode.w * 4, 0, row1 - row0, nullptr, &hide);
    frames++;
    shown.assign(rgbx.data(), rgbx.data() + size_t(mode.w) * mode.h * 4);
    osd.draw(_osd, fe->osd(), shown.data(), mode.w, mode.h);
    _frames(kp::Frame{shown.data(), mode.w, mode.h, 0, mode.h});
  };
  std::unique_lock<std::mutex> l(_m);
  for (;;) {
    _pcv.wait(l, [&] { return _quit || !_bq.empty(); });
    if (_quit) return;
    Batch b = std::move(_bq.front());
    _bq.pop_front();
    if (b.run != _run) {  // queued before a restart()
      _epool.push_back(std::move(b.syms));
      continue;
    }
    l.unlock();
    if (b.run != run) {
      run = b.run;
      frames = frames_at_t0 = 0;
      t0 = clk::now();
    }
    if (b.fe != fe) {  // another front end (a restart, another band): nothing of the pictures before
      fe = b.fe;
      hidden = hdz::HideState{};
      std::fill(rgbx.begin(), rgbx.end(), 0);
    }
    done.clear();
    if (b.gap) fe->equalize_gap();  // symbols are missing: the frame in progress goes, the next start is awaited
    const bool some = !b.syms.empty();
    if (some) fe->equalize(std::move(b.syms), on_cells, done);  // (it keeps the batch a few rounds: hdz::EqIn)
    const hdz::StatusMode *undecoded = hdz::undecoded_mode(fe->osd());
    const auto now = clk::now();
    const double dt = std::chrono::duration<double>(now - t0).count();
    l.lock();
    for (auto &v : done) _epool.push_back(std::move(v));
    if (!some) _epool.push_back(std::move(b.syms));
    if (run != _run) continue;  // restarted while decoding: these numbers are of the run before
    _st.decoded++;
    _st.frames = frames;
    _undecoded = undecoded;
    if (dt >= 1) {
      _st.fps = static_cast<float>((frames - frames_at_t0) / dt);
      frames_at_t0 = frames;
      t0 = now;
    }
  }
}

}  // namespace fpv
