#include "c5_sweep.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "channel_advisor.h"  // advisor::sideband_reach: el alcance de las bandas laterales de un VTX
#include "spectrum.h"         // kp::nearest_channel

namespace c5 {
namespace {

constexpr size_t kMaxLine = 1024;  // una linea de texto mas larga es basura: se tira
// el centro de un paso: el C5 sintoniza 2,4 y 5 GHz; fuera de esto (con margen) la cabecera esta rota. Sin este
// limite, una frecuencia absurda (el fuzzing: -9,2e18 MHz) desbordaba las cuentas de SurveyGrid
constexpr double kMinStepMhz = 2000, kMaxStepMhz = 7000;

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

std::string findReply(const std::string &buf, const std::string &key) {
    size_t pos = 0;
    for (size_t nl; (nl = buf.find('\n', pos)) != std::string::npos; pos = nl + 1) {
        std::string l = buf.substr(pos, nl - pos);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.compare(0, key.size(), key) == 0 && (l.size() == key.size() || l[key.size()] == ' ')) return l;
    }
    return {};
}

std::string fromKey(const std::string &line, const std::vector<std::string> &keys) {
    size_t at = 0;
    for (const auto &k : keys)
        if (const size_t i = line.rfind(k); i != std::string::npos) at = std::max(at, i);
    return line.substr(at);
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
            if (!checksumOk(crc32(p, need), payloadCrc_)) {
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
        line(fromKey(l, {"SWP ", "END SWEEP", "ERR "}));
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
        if (std::sscanf(l.c_str(), "SWP %lf %d %x", &mhz, &nfft, &crc) == 3 && nfft > 0 && nfft <= kMaxNfft &&
            mhz >= kMinStepMhz && mhz <= kMaxStepMhz) {  // NaN tampoco pasa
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

namespace {
// stitch, paso a paso: el centro de cada paso y sus puntos
std::vector<std::pair<double, std::vector<Bin>>> stitchSteps(const Sweep &sweep) {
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
    std::vector<std::pair<double, std::vector<Bin>>> out;
    for (const Step *s : steps) {
        std::vector<Bin> bins;
        for (int k = lo; k < hi; ++k) bins.push_back(Bin{s->centreMhz + (k - n / 2) * df, s->db[k] - floor[k]});
        out.emplace_back(s->centreMhz, std::move(bins));
    }
    return out;
}
}  // namespace

std::vector<Bin> stitch(const Sweep &sweep) {
    std::vector<Bin> out;
    for (auto &[centre, bins] : stitchSteps(sweep)) out.insert(out.end(), bins.begin(), bins.end());
    return out;
}

std::vector<fpv::SurveyStep> surveySteps(const Sweep &sweep, double gridLoHz) {
    using G = fpv::SurveyGrid;
    const double df = sweep.steps.empty() ? 0 : kFsMhz * 1e6 / sweep.steps[0].db.size();
    const int cells = std::max(1, static_cast<int>(std::lround(df / G::kBin)));  // casillas por punto (2)
    std::vector<fpv::SurveyStep> out;
    for (auto &[centre, bins] : stitchSteps(sweep)) {
        fpv::SurveyStep st;
        st.centre_hz = centre * 1e6;
        st.floor = 1;  // los puntos ya van sobre el suelo
        for (const Bin &b : bins) {
            const double p = std::pow(10.0, b.db / 10);
            const long first = std::lround((b.mhz * 1e6 - df / 2 - gridLoHz) / G::kBin);
            for (int c = 0; c < cells; ++c)
                st.bins.push_back(fpv::SurveyStep::Bin{first + c, p, p, p > G::kDutyOver ? 1.f : 0.f});
        }
        out.push_back(std::move(st));
    }
    return out;
}

std::vector<Vtx> findVtx(const std::vector<fpv::SurveyBin> &bins) {
    constexpr double kMaxDipMhz = 1;  // un bache dentro del canal (la forma del FM: medido, R1 baja 20 dB en 0,3 MHz)
    constexpr double kGapMhz = 0.3;   // mas que esto entre dos casillas: un hueco en la rejilla
    const size_t n = bins.size();
    std::vector<bool> done(n, false);  // ya es parte (o banda lateral) de algo
    std::vector<Vtx> out;
    for (;;) {
        size_t top = n;
        for (size_t i = 0; i < n; ++i)
            if (!done[i] && bins[i].mean_db >= kVtxDb && (top == n || bins[i].mean_db > bins[top].mean_db)) top = i;
        if (top == n) break;
        // su canal: hacia los dos lados mientras siga a menos de kVtxSpanDb, saltando baches cortos
        const float edge = std::max(kVtxDb, bins[top].mean_db - kVtxSpanDb);
        size_t lo = top, hi = top;
        for (size_t j = top + 1; j < n && bins[j].mhz - bins[j - 1].mhz <= kGapMhz; ++j) {
            if (bins[j].mean_db >= edge) hi = j;
            else if (bins[j].mhz - bins[hi].mhz > kMaxDipMhz) break;
        }
        for (size_t j = top; j > 0 && bins[j].mhz - bins[j - 1].mhz <= kGapMhz; --j) {
            if (bins[j - 1].mean_db >= edge) lo = j - 1;
            else if (bins[lo].mhz - bins[j - 1].mhz > kMaxDipMhz) break;
        }
        for (size_t k = lo; k <= hi; ++k) done[k] = true;
        Vtx v;
        v.snrDb = bins[top].mean_db;
        v.bwMhz = bins[hi].mhz - bins[lo].mhz + fpv::SurveyGrid::kBin / 1e6;
        double p = 0, pf = 0;
        float duty = 0;  // de su canal, no de un punto: la portadora se mueve con la imagen
        for (size_t k = lo; k <= hi; ++k) {
            duty = std::max(duty, bins[k].duty);
            const double lin = std::pow(10.0, bins[k].mean_db / 10);
            p += lin;
            pf += lin * bins[k].mhz;
        }
        v.mhz = pf / p;
        if (duty < kVtxDuty || v.bwMhz < kVtxMinBw || v.bwMhz > kVtxMaxBw) continue;
        bool sideband = false;
        for (const auto &o : out) {
            const advisor::Signal s{o.mhz, 0, VideoSystem::Analog, o.name, o.snrDb};
            sideband = sideband || (std::fabs(v.mhz - o.mhz) < advisor::kAnalogBw / 2 + advisor::sideband_reach(s) &&
                                    v.snrDb + advisor::kSidebandBelowDb <= o.snrDb);
        }
        if (sideband) continue;
        if (const auto *c = kp::nearest_channel(v.mhz)) v.name = c->name;
        out.push_back(v);
    }
    std::sort(out.begin(), out.end(), [](const Vtx &a, const Vtx &b) { return a.mhz < b.mhz; });
    return out;
}

float dutyLikeRtl(float duty) {
    if (duty <= kC5NoiseDuty) return duty;
    return std::min(1.f, kC5NoiseDuty + kDutyToRtl * (duty - kC5NoiseDuty));
}

int sweepsPerSurvey(int f0Mhz, int f1Mhz) {
    constexpr double kC5StepMs = 5.55;                  // medido: ver c5_sweep.h
    const double rtlMs = f1Mhz < 3000 ? 500 : 3000;     // un barrido del RTL8812BU en esa banda
    const int steps = std::max(0, f1Mhz - f0Mhz) / int(kStepMhz) + 1;
    return std::max(1, int(std::lround(rtlMs / (steps * kC5StepMs))));
}

void Survey::reset(double loHz, int bins, int perSurvey) {
    if (bins > 0) grid_.reset(loHz, bins);
    else grid_.reset(), bins = fpv::SurveyGrid::kBins;
    recent_.reset(grid_.lo_hz(), bins);
    recent_.set_memory(kRecentS);
    perSurvey_ = std::max(1, perSurvey);
    band24_ = grid_.lo_hz() < 3e9;
    peak_.assign(size_t(bins), 0);
    prevPeak_.assign(size_t(bins), 0);
}

void Survey::add(const Sweep &sweep, double tS) {
    for (const auto &st : surveySteps(sweep, grid_.lo_hz())) {
        grid_.merge(st, tS);
        recent_.merge(st, tS);
        for (const auto &b : st.bins) {
            if (b.index < 0 || size_t(b.index) >= peak_.size()) continue;
            double &p = peak_[size_t(b.index)];
            p = std::max(p, b.peak);
        }
    }
    grid_.end_sweep();
    if (grid_.sweeps() % perSurvey_ == 0) {  // acaba un barrido del analizador
        prevPeak_.swap(peak_);
        std::fill(peak_.begin(), peak_.end(), 0.0);
    }
}

int Survey::sweeps() const { return grid_.sweeps() / perSurvey_; }

std::vector<fpv::SurveyBin> Survey::spectrum() const {
    auto out = grid_.spectrum();
    for (auto &b : out) {
        if (band24_) b.duty = dutyLikeRtl(b.duty);
        const long i = std::lround((b.mhz * 1e6 - grid_.lo_hz()) / fpv::SurveyGrid::kBin - 0.5);
        if (i < 0 || size_t(i) >= peak_.size()) continue;
        // el barrido en curso y el anterior: justo al acabar uno, la cascada aun lo esta leyendo (src/waterfall.h)
        const double p = std::max(peak_[size_t(i)], prevPeak_[size_t(i)]);
        if (p > 0) b.last_peak_db = static_cast<float>(10 * std::log10(p));  // ya sobre el suelo (floor 1)
    }
    return out;
}

std::vector<Vtx> Survey::vtx() const {
    auto out = findVtx(spectrum());
    const size_t known = out.size();
    for (const auto &r : findVtx(recent_.spectrum())) {
        const bool same = std::any_of(out.begin(), out.begin() + long(known), [&r](const Vtx &v) {
            return std::fabs(v.mhz - r.mhz) < (v.bwMhz + r.bwMhz) / 2;
        });
        if (!same) out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const Vtx &a, const Vtx &b) { return a.mhz < b.mhz; });
    return out;
}

}  // namespace c5
