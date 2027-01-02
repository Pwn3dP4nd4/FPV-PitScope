#include "h264_fields.h"

#include <algorithm>

namespace {
// estos campos seguidos sin sacar una imagen (~1 s, mas de una imagen entera): no hay forma
constexpr int kMaxFailed = 40;
// los que se guardan a la espera (~0,3 s): el navegador tarda 1 ms en cada uno (medido); con mas, va detras o no
// contesta
constexpr size_t kMaxWaiting = 16;
}  // namespace

bool H264Fields::failed() const { return failed_ >= kMaxFailed; }

void H264Fields::add(const c5::CodedField &f) {
    if (width_ != f.width || height_ != f.height) {  // el primero, o cambio la norma
        for (auto &d : decoder_) d = make_(f.width, f.height);
        waiting_.clear();
        width_ = f.width;
        height_ = f.height;
    }
    if (waiting_.size() >= kMaxWaiting) {
        gate_ = {};  // este se pierde: hasta la siguiente imagen entera
        ++failed_;
        return;
    }
    if (!gate_.pass(f)) return;
    c5::CodedField head = f;
    head.data.clear();
    waiting_.push_back({std::move(head), {}});
    const auto &d = decoder_[f.second];
    if (d) d->decode(f.data, [this, seq = f.seq](std::vector<uint8_t> nv12) { decoded(seq, std::move(nv12)); });
    else decoded(f.seq, {});
}

void H264Fields::decoded(unsigned seq, std::vector<uint8_t> nv12) {
    const auto it = std::find_if(waiting_.begin(), waiting_.end(),
                                 [&](const Waiting &w) { return w.field.seq == seq && !w.nv12; });
    if (it == waiting_.end()) return;
    failed_ = nv12.empty() ? failed_ + 1 : 0;
    it->nv12 = std::move(nv12);
    while (!waiting_.empty() && waiting_.front().nv12) {
        const Waiting w = std::move(waiting_.front());
        waiting_.pop_front();
        out_(w.field, *w.nv12);
    }
}
