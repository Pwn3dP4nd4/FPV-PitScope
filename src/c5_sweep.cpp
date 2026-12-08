#include "c5_sweep.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace c5 {
namespace {

constexpr size_t kMaxLine = 1024;  // una linea de texto mas larga es basura: se tira

float median(std::vector<float> v) {
    const size_t m = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + m, v.end());
    if (v.size() % 2) return v[m];
    return (v[m] + *std::max_element(v.begin(), v.begin() + m)) / 2;
}

}  // namespace

std::string sweepCommand(int loMhz, int hiMhz) {
    char s[96];
    std::snprintf(s, sizeof s, "SWEEP %d %d %d %d %d %d", loMhz, hiMhz, int(kStepMhz), kRateIdx, kNfft, kNavg);
    return s;
}

uint32_t crc32(const uint8_t *data, size_t n) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ data[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::vector<Sweep> SweepReader::feed(const char *data, size_t n) {
    buf_.append(data, n);
    size_t pos = 0;
    for (;;) {
        if (wantPayload_) {
            const size_t need = size_t(payloadNfft_) * 2;
            if (buf_.size() - pos < need) break;
            const auto *p = reinterpret_cast<const uint8_t *>(buf_.data() + pos);
            pos += need;
            wantPayload_ = false;
            if (crc32(p, need) != payloadCrc_) {
                cur_.badSteps++;
                continue;
            }
            Step s{payloadMhz_, std::vector<float>(payloadNfft_)};
            for (int k = 0; k < payloadNfft_; ++k)
                s.db[k] = static_cast<int16_t>(p[2 * k] | p[2 * k + 1] << 8) / 100.f;
            cur_.steps.push_back(std::move(s));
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
        line(l);
    }
    buf_.erase(0, pos);
    std::vector<Sweep> out;
    out.swap(done_);
    return out;
}

void SweepReader::line(const std::string &l) {
    if (l.rfind("SWP ", 0) == 0) {
        double mhz = 0;
        int nfft = 0;
        unsigned crc = 0;
        if (std::sscanf(l.c_str(), "SWP %lf %d %x", &mhz, &nfft, &crc) == 3 && nfft > 0 && nfft <= kMaxNfft) {
            wantPayload_ = true;
            payloadMhz_ = mhz;
            payloadNfft_ = nfft;
            payloadCrc_ = crc;
        } else {
            cur_.badSteps++;  // sin saber cuantos datos trae: lo que siga se descarta hasta la siguiente linea valida
        }
    } else if (l.rfind("END SWEEP", 0) == 0) {
        done_.push_back(std::move(cur_));
        cur_ = Sweep{};
    } else if (l.rfind("ERR ", 0) == 0) {
        error_ = l.substr(4);
        cur_ = Sweep{};  // el barrido se corto
    }
}

std::vector<Bin> stitch(const Sweep &sweep) {
    if (sweep.steps.empty()) return {};
    const int n = static_cast<int>(sweep.steps[0].db.size());
    const double df = kFsMhz / n;
    const int half = static_cast<int>(std::lround(kStepMhz / 2 / df));
    const int lo = std::max(0, n / 2 - half), hi = std::min(n, n / 2 + half);  // [lo, hi)
    std::vector<const Step *> steps;
    for (const auto &s : sweep.steps)
        if (static_cast<int>(s.db.size()) == n) steps.push_back(&s);
    std::vector<float> floor(n);
    std::vector<float> column(steps.size());
    for (int k = lo; k < hi; ++k) {
        for (size_t i = 0; i < steps.size(); ++i) column[i] = steps[i]->db[k];
        floor[k] = median(column);
    }
    std::vector<Bin> out;
    out.reserve(steps.size() * (hi - lo));
    for (const Step *s : steps)
        for (int k = lo; k < hi; ++k) out.push_back(Bin{s->centreMhz + (k - n / 2) * df, s->db[k] - floor[k]});
    return out;
}

}  // namespace c5
