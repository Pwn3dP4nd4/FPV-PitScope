#include "c5_video.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "c5_sweep.h"  // crc32, fromKey

namespace c5 {
namespace {

constexpr size_t kMaxLine = 1024;  // una linea de texto mas larga es basura: se tira
constexpr size_t kMaxLines = 4096;  // lineas por trama: mas, la cabecera esta rota
constexpr size_t kMaxPx = 256;      // lo mas que manda el firmware
constexpr size_t kRecord = 8;       // bytes de cada linea antes de sus pixeles
constexpr int kBlank = 64, kWhite = 213;  // niveles del C5

// Lineas activas de cada campo (ITU): PAL 23-310 y 336-623 (576 filas); NTSC 21-262 y 283-524 (484)
struct Fields {
    int first1, first2, rows;
};
constexpr Fields kPal{23, 336, 576}, kNtsc{21, 283, 484};

// La fila de una linea; -1 si no es activa
int rowOf(int line, const Fields &f) {
    const int half = f.rows / 2;
    if (line >= f.first1 && line < f.first1 + half) return 2 * (line - f.first1);
    if (line >= f.first2 && line < f.first2 + half) return 2 * (line - f.first2) + 1;
    return -1;
}

uint8_t luma(uint8_t level) {
    return uint8_t(std::clamp((int(level) - kBlank) * 255 / (kWhite - kBlank), 0, 255));
}

}  // namespace

std::string videoCommand() {
    char s[64];
    std::snprintf(s, sizeof s, "VFM 2 2 %d 0 0 1 850", kVideoPx);
    return s;
}

std::string tuneCommand(double carrierMhz) {
    char s[32];
    std::snprintf(s, sizeof s, "FREQ %d", int(std::floor(carrierMhz)) - kVideoLoBelowMhz);
    return s;
}

std::vector<VideoFrame> VideoReader::feed(const char *data, size_t n) {
    buf_.append(data, n);
    size_t pos = 0;
    for (;;) {
        if (wantPayload_) {
            const size_t need = lines_ * (kRecord + px_);
            if (buf_.size() - pos < need) break;
            const auto *p = reinterpret_cast<const uint8_t *>(buf_.data() + pos);
            pos += need;
            wantPayload_ = false;
            if (crc32(p, need) != crc_) {
                bad_++;
                continue;
            }
            VideoFrame f{st_, {}};
            for (size_t i = 0; i < lines_; ++i, p += kRecord + px_) {
                const uint8_t *px = p + kRecord;
                f.lines.push_back(VideoLine{p[0] | p[1] << 8, p[2], std::vector<uint8_t>(px, px + px_)});
            }
            done_.push_back(std::move(f));
            continue;
        }
        const size_t nl = buf_.find('\n', pos);
        if (nl == std::string::npos) {
            if (buf_.size() - pos > kMaxLine) pos = buf_.size();
            break;
        }
        std::string l = buf_.substr(pos, nl - pos);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        pos = nl + 1;
        line(fromKey(l, {"VFL ", "ERR "}));
    }
    buf_.erase(0, pos);
    std::vector<VideoFrame> out;
    out.swap(done_);
    return out;
}

void VideoReader::line(const std::string &l) {
    if (l.rfind("VFL ", 0) == 0) {
        unsigned seq = 0, us = 0, nlines = 0, px = 0, gap = 0, crc = 0, st = 0;
        int tip = 0, blank = 0;
        if (std::sscanf(l.c_str(), "VFL %u %u %u %u %u %x %d %d %u", &seq, &us, &nlines, &px, &gap, &crc, &tip, &blank,
                        &st) == 9 &&
            nlines <= kMaxLines && px > 0 && px <= kMaxPx) {
            wantPayload_ = true;
            lines_ = nlines;
            px_ = px;
            crc_ = crc;
            st_ = st;
        } else {
            bad_++;  // sin saber cuantos datos trae: lo que siga se salta hasta la siguiente linea valida
        }
    } else if (l.rfind("ERR ", 0) == 0) {
        error_ = l.substr(4);
    }
}

void Picture::start(int width, bool ntsc) {
    ntsc_ = ntsc;
    cur_ = Gray{width, (ntsc ? kNtsc : kPal).rows, {}};
    cur_.px.assign(size_t(cur_.width) * cur_.height, 0);
    written_.assign(size_t(cur_.height), false);
    any_ = false;
}

std::vector<Gray> Picture::add(const VideoFrame &frame) {
    std::vector<Gray> out;
    for (const VideoLine &l : frame.lines) {
        if (l.line <= 0 || l.px.empty()) continue;
        const bool ntsc = l.flags & kLineNtsc;
        if (ntsc != ntsc_ || int(l.px.size()) != cur_.width) start(int(l.px.size()), ntsc);
        if (l.line < last_ && any_) {  // la numeracion vuelve a empezar: imagen completa
            Gray g = cur_;
            for (int r = 0; r < g.height; ++r)  // las filas que nunca llegaron, como la de encima (o la de debajo)
                if (!written_[size_t(r)]) {
                    const int from = r > 0 ? r - 1 : 1;
                    const auto src = g.px.begin() + ptrdiff_t(from) * g.width;
                    std::copy_n(src, g.width, g.px.begin() + ptrdiff_t(r) * g.width);
                }
            out.push_back(std::move(g));
        }
        last_ = l.line;
        const int row = rowOf(l.line, ntsc ? kNtsc : kPal);
        if (row < 0) continue;
        std::transform(l.px.begin(), l.px.end(), cur_.px.begin() + ptrdiff_t(row) * cur_.width, luma);
        written_[size_t(row)] = any_ = true;
    }
    return out;
}

}  // namespace c5
