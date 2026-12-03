#include "digital_scan.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "log.h"       // kepyur: KP_LOGI
#include "spectrum.h"  // kepyur: kp::fft_inplace

namespace kpx {

namespace {
constexpr float kAboveFloorDb = 6;     // la banda ocupada: lo que pasa de suelo + 6 dB (como find_humps)
constexpr float kMinSnrDb = 8;         // nivel mediano del bloque sobre el suelo
constexpr double kMinVisible = 6e6;    // un trozo menor no se considera (ni para unirlo con el paso vecino)
constexpr double kJoinGap = 0.5e6;     // huecos estrechos dentro del bloque (portadora nula en DC, etc.)
constexpr double kClipMargin = 0.3e6;  // a menos de esto del borde del margen util: cortado
constexpr float kMinFlat = 0.5f;       // OFDM ~0.95, con multitrayecto 0.56-0.77; FM analogico 0.12-0.38
constexpr float kMinFlatTdd = 0.3f;    // con la trama de DJI (ver step_done)
constexpr float kMinFlatNarrow = 0.45f;  // y a 10 MHz (ver min_flat_dji)
constexpr float kMinDuty = 0.9f;       // HDZero emite sin parar; el WiFi va a rafagas
constexpr double kMinWidth = 12e6, kMaxWidth = 31e6;
constexpr double kDjiMinWidth = 7e6, kDjiMaxWidth = 41e6;  // con la trama de DJI: a 10 MHz ocupa ~9; a 40, ~36
constexpr double kMinOverlap = 1e6;    // dos trozos de una senal, en pasos vecinos, se solapan al menos esto
constexpr float kSkirtDb = 20;         // con gap_floor, los flancos cuentan hasta esto por debajo del nivel del paso
// Lo mas que se toma por ondulacion de una sola senal (una real de cerca, ~11 dB). Un valle mas hondo separa dos; si
// un paso baja mas que esto, la senal no lo llena: tiene al lado ruido u hombros
constexpr float kRippleDb = 14;
// Un DJI de 10 MHz no lo es si tiene algo a menos de kAloneGap (el otro trozo de uno de 20 con un corte del
// multitrayecto; los canales de DJI dejan mas) ni si acaba a menos de kAloneEdge del margen util, donde no se ve que
// hay al lado. Entero y con ese margen esta siempre en algun paso: se solapan 13 MHz y ocupa ~10
constexpr double kAloneGap = 3e6, kAloneEdge = 1.5e6, kAloneMinWidth = 0.3e6;
constexpr int kFullRejects = 2, kFullSkip = 5;  // ver wants_timing()
constexpr double kHdzWideMin = 22e6, kHdzNarrowMin = 14e6;  // 27 y 17 MHz nominales
constexpr double kHdzMaxOffMHz = 2;    // centro medido frente al canal (cristales del VTX y del adaptador)
// tramas TDD (tdd_frame)
constexpr int kTddFrames = 2, kTddSlice = 256 * kTddFrames;  // rodajas de 2 FFT de 256 (12.8 us a 40 MS/s)
constexpr size_t kMinSlices = 64;  // para mirar las pausas (gap_floor)
constexpr double kTddMinFrame = 1e-3, kTddMaxFrame = 4e-3;  // al menos 3 tramas en los 12 ms de un paso
constexpr double kTddOnMin = 0.15, kTddOnMax = 0.95;        // ni casi callado ni continuo (HDZero)
constexpr double kSameRhythm = 0.8;    // dos partes del paso son la misma senal (same_rhythm, 0..1)
constexpr double kTddMinRepeat = 0.7;  // cuanto se repite el patron un periodo despues, descontado el azar (0..1)
constexpr double kDjiFrame = 2.5e-3, kDjiFrameTol = 0.1e-3;

bool dji_frame(double frame_s) { return std::fabs(frame_s - kDjiFrame) <= kDjiFrameTol; }

// Planitud que se pide a un DJI. A 10 MHz, mas: mide lo mismo de ancho que el FM analogico, que tambien puede dar un
// "periodo" y suele ser menos plano. No basta sola: en analogico NTSC real, 10 de 774 bloques de 7-12 MHz pasaban de
// 0.45 (hasta 0.59) y a esos solo los descarta la trama (ninguno la tenia)
float min_flat_dji(double width_hz) { return width_hz < kMinWidth ? kMinFlatNarrow : kMinFlatTdd; }

float percentile(std::vector<float> v, size_t pct) {
    if (v.empty()) return 0;
    const auto at = v.begin() + static_cast<std::ptrdiff_t>(v.size() * pct / 100);
    std::nth_element(v.begin(), at, v.end());
    return *at;
}

std::vector<float> median_smooth(const std::vector<float> &db, double bin) {
    // como el suavizado de kepyur (spectrum.cpp): mediana en +-0.3 MHz, quita espurias estrechas
    const int n = static_cast<int>(db.size());
    const int hw = std::max(2, static_cast<int>(0.3e6 / bin));
    std::vector<float> sm(n), win;
    for (int i = 0; i < n; i++) {
        win.clear();
        for (int k = std::max(0, i - hw); k <= std::min(n - 1, i + hw); k++) win.push_back(db[k]);
        std::nth_element(win.begin(), win.begin() + win.size() / 2, win.end());
        sm[i] = win[win.size() / 2];
    }
    return sm;
}

float median_of(std::vector<float> v) { return percentile(std::move(v), 50); }

// Espectro suavizado y los bins de su margen util [lo, hi]: fuera, el filtro del chip cae y bajaria el suelo
struct Passband {
    std::vector<float> sm;
    double bin = 0;
    int lo = 0, hi = -1;
    double freq(int i) const { return (i - static_cast<int>(sm.size()) / 2) * bin; }
    bool usable() const { return hi - lo >= 16; }
    std::vector<float> levels() const { return {sm.begin() + lo, sm.begin() + hi + 1}; }
};

Passband passband(const std::vector<float> &db, double fs, double edge_hz) {
    Passband b;
    const int n = static_cast<int>(db.size());
    if (n < 64) return b;
    b.bin = fs / n;
    b.sm = median_smooth(db, b.bin);
    b.lo = n;
    for (int i = 0; i < n; i++)
        if (std::fabs(b.freq(i)) < edge_hz) {
            b.lo = std::min(b.lo, i);
            b.hi = std::max(b.hi, i);
        }
    return b;
}

// tramos [i, j) por encima del umbral, uniendo los separados por huecos estrechos
std::vector<std::pair<int, int>> runs_above(const Passband &b, float thr) {
    std::vector<std::pair<int, int>> runs;
    for (int i = b.lo; i <= b.hi;) {
        if (b.sm[i] <= thr) {
            i++;
            continue;
        }
        int j = i;
        while (j <= b.hi && b.sm[j] > thr) j++;
        if (!runs.empty() && (i - runs.back().second) * b.bin <= kJoinGap) runs.back().second = j;
        else runs.emplace_back(i, j);
        i = j;
    }
    return runs;
}

// Hay un punto kRippleDb por debajo de lo mas alto que tiene a cada lado
bool has_valley(const std::vector<float> &v) {
    if (v.empty()) return false;
    std::vector<float> right(v);  // lo mas alto desde cada punto hasta el final
    for (size_t i = v.size() - 1; i-- > 0;) right[i] = std::max(right[i], right[i + 1]);
    float left = v[0];
    for (size_t i = 0; i < v.size(); i++) {
        left = std::max(left, v[i]);
        if (std::min(left, right[i]) - v[i] >= kRippleDb) return true;
    }
    return false;
}

// El bloque del tramo [i, j): su banda, si esta cortado y su planitud, con snr_db sobre floor
WideRegion make_region(const Passband &b, int i, int j, double edge_hz, float floor) {
    WideRegion r;
    r.f0_hz = b.freq(i) - b.bin / 2;
    r.f1_hz = b.freq(j - 1) + b.bin / 2;
    r.clip_lo = r.f0_hz <= -edge_hz + kClipMargin;
    r.clip_hi = r.f1_hz >= edge_hz - kClipMargin;
    const std::vector<float> in(b.sm.begin() + i, b.sm.begin() + j);
    const float top = median_of(in);
    r.snr_db = top - floor;
    int flat = 0;
    for (float v : in) flat += std::fabs(v - top) <= 3.f;
    r.flat = static_cast<float>(flat) / static_cast<float>(in.size());
    r.valley = has_valley(in);
    // sin los hombros: del primer al ultimo punto a menos de kRippleDb de lo mas alto
    const float low = *std::max_element(in.begin(), in.end()) - kRippleDb;
    const auto high = [&](float v) { return v >= low; };
    const auto c0 = std::find_if(in.begin(), in.end(), high) - in.begin();
    const auto c1 = std::find_if(in.rbegin(), in.rend(), high) - in.rbegin();
    r.core0_hz = r.f0_hz + static_cast<double>(c0) * b.bin;
    r.core1_hz = r.f1_hz - static_cast<double>(c1) * b.bin;
    return r;
}

// El tramo k no tiene otro (que no sea una espuria) pegado, ni el borde del margen util
bool is_alone(const Passband &b, const std::vector<std::pair<int, int>> &runs, size_t k, double edge_hz) {
    const auto [i, j] = runs[k];
    if (b.freq(i) < -edge_hz + kAloneEdge || b.freq(j - 1) > edge_hz - kAloneEdge) return false;
    for (size_t o = 0; o < runs.size(); o++) {
        if (o == k || (runs[o].second - runs[o].first) * b.bin < kAloneMinWidth) continue;
        const int gap = o < k ? i - runs[o].second : runs[o].first - j;
        if (gap * b.bin < kAloneGap) return false;
    }
    return true;
}

// Una FFT de 256 (Hann, sin fftshift) tras otra, por rodajas de `frames`: each(rodaja, espectro)
constexpr int kFft = 256;
template <class Each>
void for_each_fft(const cf *x, size_t slices, int frames, Each each) {
    std::vector<float> win(kFft);
    for (int i = 0; i < kFft; i++) win[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * M_PI * i / kFft));
    std::vector<kp::cf> buf(kFft);
    for (size_t s = 0; s < slices; s++)
        for (int fr = 0; fr < frames; fr++) {
            const cf *src = x + (s * static_cast<size_t>(frames) + static_cast<size_t>(fr)) * kFft;
            for (int i = 0; i < kFft; i++) buf[i] = src[i] * win[i];
            kp::fft_inplace(buf.data(), kFft);
            each(s, buf);
        }
}

// Bins de esas FFT entre a y b (Hz)
std::vector<int> fft_bins(double fs, double a, double b) {
    std::vector<int> bins;
    for (int k = 0; k < kFft; k++) {
        const double f = (k < kFft / 2 ? k : k - kFft) * fs / kFft;
        if (f >= a && f <= b) bins.push_back(k);
    }
    return bins;
}

// Potencia de x en esos bins por rodajas de `frames` FFT de 256 seguidas. Vacio si no hay bins
std::vector<double> bins_power(const cf *x, size_t slices, int frames, const std::vector<int> &bins) {
    if (bins.empty()) return {};
    std::vector<double> p(slices, 0);
    for_each_fft(x, slices, frames, [&](size_t s, const std::vector<kp::cf> &spec) {
        for (int k : bins) p[s] += std::norm(spec[k]);
    });
    return p;
}

// Potencia de x en la banda [f0, f1] (sin el 10 % de cada lado: los bordes caen) por rodajas de `frames` FFT de 256
// (Hann) seguidas. Vacio si la banda no cae en ningun bin.
std::vector<double> band_power(const cf *x, size_t slices, int frames, double fs, double f0_hz, double f1_hz) {
    const double w = f1_hz - f0_hz;
    return bins_power(x, slices, frames, fft_bins(fs, f0_hz + 0.1 * w, f1_hz - 0.1 * w));
}

// Emitiendo (1) / hueco (0) por rodaja: a medio camino (en dB) entre el ruido (percentil 5: los huecos) y el nivel
// (percentil 90). Vacio si la senal no destaca lo bastante del ruido.
std::vector<char> on_off(const std::vector<double> &power) {
    const size_t n = power.size();
    std::vector<float> p(n);
    for (size_t i = 0; i < n; i++) p[i] = static_cast<float>(10 * std::log10(power[i] + 1e-9));
    std::vector<float> sorted = p;
    std::sort(sorted.begin(), sorted.end());
    const float lo = sorted[n * 5 / 100], hi = sorted[n * 90 / 100];
    if (hi - lo < kMinSnrDb) return {};
    const float thr = (lo + hi) / 2;
    std::vector<char> up(n);
    for (size_t i = 0; i < n; i++) up[i] = p[i] > thr;
    return up;
}

// El 10 % de los bins con menos potencia: de donde sale el suelo aparente
std::vector<int> lowest(const std::vector<double> &power, std::vector<int> bins) {
    std::sort(bins.begin(), bins.end(), [&](int a, int b) { return power[a] < power[b]; });
    bins.resize(bins.size() / 10);
    return bins;
}

// Los dos emiten y callan a la vez (coincidencias, descontado el azar). Si lo mas bajo de un paso lleno no lo hace con
// el resto, son dos senales (un DJI de 20 MHz y un WiFi pegado), no una que lo llena
bool same_rhythm(const std::vector<char> &a, const std::vector<char> &b) {
    if (a.empty() || a.size() != b.size()) return false;
    double same = 0, qa = 0, qb = 0;
    for (size_t i = 0; i < a.size(); i++) {
        same += a[i] == b[i];
        qa += a[i];
        qb += b[i];
    }
    const double n = static_cast<double>(a.size());
    const double chance = (qa * qb + (n - qa) * (n - qb)) / (n * n);
    return chance < 1 && (same / n - chance) / (1 - chance) >= kSameRhythm;
}

// Con poca SNR alguna rodaja de ruido cae bajo el umbral en mitad de una rafaga: huecos de menos de 3 rodajas
// (~38 us; los de la trama, 80 us o mas) se rellenan.
void fill_short_gaps(std::vector<char> &up) {
    const size_t n = up.size();
    for (size_t i = 1; i < n;) {
        if (up[i]) {
            i++;
            continue;
        }
        size_t j = i;
        while (j < n && !up[j]) j++;
        if (j < n && up[i - 1] && j - i < 3)
            for (size_t k = i; k < j; k++) up[k] = 1;
        i = j;
    }
}

// El patron emitir/callar se repite igual un periodo despues, sea como sea la trama (DJI con video: 1.73 + 0.37 ms
// emitiendo; sin enlace con las gafas: 0.41 + 0.43 ms y un hueco de 1.53 ms). repeat: coincidencias con el desfase
// descontando las que habria por azar (q^2 + (1-q)^2, q: la parte emitiendo): 1 = identico, 0 = como el WiFi, sin
// ritmo. El periodo, en rodajas: el primer maximo casi tan bueno como el mejor (2 y 3 periodos tambien coinciden);
// 0 si no se repite.
size_t repeat_lag(const std::vector<char> &up, double q, size_t lagLo, size_t lagHi) {
    const size_t n = up.size();
    const double chance = q * q + (1 - q) * (1 - q);
    std::vector<double> repeat(lagHi + 1, -1);
    double best = -1;
    for (size_t lag = lagLo; lag <= lagHi; lag++) {
        size_t same = 0;
        for (size_t i = 0; i + lag < n; i++) same += up[i] == up[i + lag];
        const double m = static_cast<double>(same) / static_cast<double>(n - lag);
        repeat[lag] = (m - chance) / (1 - chance);
        best = std::max(best, repeat[lag]);
    }
    if (best < kTddMinRepeat) return 0;
    for (size_t lag = lagLo; lag <= lagHi; lag++) {
        if (repeat[lag] < best - 0.05) continue;
        while (lag < lagHi && repeat[lag + 1] > repeat[lag]) lag++;
        return lag;
    }
    return 0;
}

// Con el suelo normal, la ondulacion de un DJI de 40 MHz puede dejar a la vista solo trozos suyos: de ahi salen las
// senales de kMinWidth a kMaxWidth, menos un DJI dentro de otro mas ancho de filled. Que el ancho lleve la trama en
// todos los pasos no asegura que sea uno de 40 MHz. Medido con IQ real mezclado en dos pasos artificiales: 6 de
// 20 MHz salieron con 31-33.5 MHz al unirse con un WiFi (incompleto, de una grabacion con un ritmo de 2.5 ms; en 3 de
// los 6, el WiFi solo no tenia la trama). Las de filled, si no se solapan con ellas
std::vector<DigitalSignal> merge_views(const std::vector<DigitalSignal> &normal,
                                       const std::vector<DigitalSignal> &filled) {
    std::vector<DigitalSignal> sure;
    for (const auto &s : normal) {
        const auto piece_of = [&](const DigitalSignal &wide) {
            return s.kind == Kind::DJI && wide.width_hz > kMaxWidth &&
                   std::fabs(s.centre_hz - wide.centre_hz) < wide.width_hz / 2;
        };
        if (s.width_hz >= kMinWidth && s.width_hz <= kMaxWidth && std::none_of(filled.begin(), filled.end(), piece_of))
            sure.push_back(s);
    }
    std::vector<DigitalSignal> out = sure;
    for (const auto &s : filled) {
        const auto overlaps = [&](const DigitalSignal &o) {
            return std::fabs(o.centre_hz - s.centre_hz) < (o.width_hz + s.width_hz) / 2;
        };
        if (std::none_of(sure.begin(), sure.end(), overlaps)) out.push_back(s);
    }
    return out;
}

void log_blocks(const std::vector<WideRegion> &blocks, double centre_hz, const char *view = "") {
    for (const auto &r : blocks)
        KP_LOGI("digital: %.1f MHz step%s, block %.1f..%.1f MHz%s%s, %.1f dB, flat %.2f, duty %.2f, frame %.3f ms",
                centre_hz / 1e6, view, (centre_hz + r.f0_hz) / 1e6, (centre_hz + r.f1_hz) / 1e6,
                r.clip_lo ? " [cut low]" : "", r.clip_hi ? " [cut high]" : "", r.snr_db, r.flat, r.duty,
                r.frame_s * 1e3);
}
}  // namespace

std::vector<WideRegion> find_wide_regions(const std::vector<float> &db, double fs, double edge_hz,
                                          std::optional<float> gap_floor) {
    std::vector<WideRegion> out;
    const Passband b = passband(db, fs, edge_hz);
    if (!b.usable()) return out;
    // suelo: percentil 10 del margen util (una senal de 27 MHz ocupa ~80 % de los 33 MHz)
    float floor = percentile(b.levels(), 10);
    float thr = floor + kAboveFloorDb;
    if (gap_floor) {
        floor = *gap_floor;
        thr = std::max(floor + kAboveFloorDb, median_of(b.levels()) - kSkirtDb);
    }
    const auto runs = runs_above(b, thr);
    for (size_t k = 0; k < runs.size(); k++) {
        WideRegion r = make_region(b, runs[k].first, runs[k].second, edge_hz, floor);
        r.alone = is_alone(b, runs, k, edge_hz);
        if (r.f1_hz - r.f0_hz >= kMinVisible) out.push_back(r);
    }
    return out;
}

std::optional<float> gap_floor(const std::vector<float> &db, const cf *x, size_t n, double fs, double edge_hz) {
    const Passband b = passband(db, fs, edge_hz);
    const size_t slices = n / kTddSlice;
    if (!b.usable() || slices < kMinSlices) return std::nullopt;
    // Paso lleno: lo mas bajo es casi tan alto como lo mas alto. Si no, los hombros de un DJI de 20 MHz fuerte (a
    // 17.8 dB de su nivel, medido) pasaban por senal y el bloque llegaba a los dos bordes
    if (percentile(b.levels(), 90) - percentile(b.levels(), 10) >= kRippleDb) return std::nullopt;
    const std::vector<char> up = on_off(band_power(x, slices, kTddFrames, fs, -edge_hz, edge_hz));
    if (up.empty()) return std::nullopt;
    std::vector<double> all(kFft, 0), gaps(kFft, 0);
    size_t quiet = 0;
    // las rodajas de los bordes de una pausa pueden llevar parte de la rafaga
    const auto inside_gap = [&](size_t s) { return s > 0 && s + 1 < slices && !up[s - 1] && !up[s] && !up[s + 1]; };
    for (size_t s = 0; s < slices; s++) quiet += inside_gap(s);
    if (quiet == 0) return std::nullopt;
    for_each_fft(x, slices, kTddFrames, [&](size_t s, const std::vector<kp::cf> &spec) {
        const bool gap = inside_gap(s);
        for (int k = 0; k < kFft; k++) {
            all[k] += std::norm(spec[k]) / static_cast<double>(slices);
            if (gap) gaps[k] += std::norm(spec[k]) / static_cast<double>(quiet);
        }
    });
    const std::vector<int> bins = fft_bins(fs, -edge_hz, edge_hz);
    if (!same_rhythm(up, on_off(bins_power(x, slices, kTddFrames, lowest(all, bins))))) return std::nullopt;
    // a la escala de db: lo que baja el espectro en las pausas frente al de todo el paso, que es el de db
    std::vector<float> whole, silent;
    for (int k : bins) {
        whole.push_back(static_cast<float>(10 * std::log10(all[k] + 1e-9)));
        silent.push_back(static_cast<float>(10 * std::log10(gaps[k] + 1e-9)));
    }
    const float noise = median_of(b.levels()) - median_of(whole) + percentile(silent, 10);
    // si no lo supera en mas de esto, lo que se ve abajo ya es el ruido
    if (percentile(b.levels(), 10) - noise <= kAboveFloorDb) return std::nullopt;
    return noise;
}

float band_duty(const cf *x, size_t n, double fs, double f0_hz, double f1_hz) {
    // rodajas de 4096 muestras (~0.1 ms a 40 MS/s), cada una 16 FFT de 256; potencia media en la banda.
    // Presente = a menos de 6 dB del percentil 95 de las rodajas.
    constexpr int kFrames = 16, kSlice = 256 * kFrames;
    const size_t slices = n / kSlice;
    if (slices < 8) return 0;
    const std::vector<double> p = band_power(x, slices, kFrames, fs, f0_hz, f1_hz);
    if (p.empty()) return 0;
    std::vector<double> sorted = p;
    std::sort(sorted.begin(), sorted.end());
    const double ref = sorted[std::min(sorted.size() - 1, sorted.size() * 95 / 100)];
    size_t on = 0;
    for (double v : p) on += v >= ref / 4;
    return static_cast<float>(on) / static_cast<float>(slices);
}

double tdd_frame(const cf *x, size_t n, double fs, double f0_hz, double f1_hz) {
    const size_t slices = n / kTddSlice;
    const double sliceS = kTddSlice / fs;
    if (slices * sliceS < 3 * kTddMinFrame) return 0;
    const std::vector<double> power = band_power(x, slices, kTddFrames, fs, f0_hz, f1_hz);
    if (power.empty()) return 0;
    std::vector<char> up = on_off(power);
    if (up.empty()) return 0;
    fill_short_gaps(up);
    size_t on = 0;
    for (char u : up) on += u;
    const double q = static_cast<double>(on) / static_cast<double>(slices);
    if (q < kTddOnMin || q > kTddOnMax) return 0;
    const size_t lagLo = static_cast<size_t>(std::ceil(kTddMinFrame / sliceS));
    const size_t lagHi = std::min(slices / 2, static_cast<size_t>(kTddMaxFrame / sliceS));
    return static_cast<double>(repeat_lag(up, q, lagLo, lagHi)) * sliceS;
}

const std::vector<double> &hdzero_channels_mhz() {
    static const std::vector<double> ch = {5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917,  // R1-R8
                                           5705, 5740, 5760, 5800,                          // E1 F1 F2 F4
                                           5362, 5399, 5436, 5473, 5510, 5547, 5584, 5621}; // L1-L8
    return ch;
}

Kind classify(double centre_hz, double width_hz, double frame_s) {
    const bool dji = dji_frame(frame_s);
    if (width_hz < (dji ? kDjiMinWidth : kMinWidth) || width_hz > (dji ? kDjiMaxWidth : kMaxWidth)) return Kind::None;
    if (dji) return Kind::DJI;
    if (frame_s > 0) return Kind::Other;  // HDZero no tiene huecos
    bool onChannel = false;
    for (double c : hdzero_channels_mhz()) onChannel = onChannel || std::fabs(centre_hz / 1e6 - c) <= kHdzMaxOffMHz;
    if (onChannel && width_hz >= kHdzWideMin) return Kind::HDZero;
    if (onChannel && width_hz >= kHdzNarrowMin) return Kind::HDZeroNarrow;
    return Kind::Other;
}

const char *kind_code(Kind k) {
    switch (k) {
    case Kind::HDZero: return "hdzero";
    case Kind::HDZeroNarrow: return "hdzero_narrow";
    case Kind::DJI: return "dji";
    case Kind::Other: return "digital";
    case Kind::None: break;
    }
    return "";
}

void DigitalScan::reset() { *this = DigitalScan{}; }

void DigitalScan::next_sweep() {
    normal_ = filled_ = View{};
    havePrev_ = false;
}

void DigitalScan::analyse(const std::vector<float> &db, const cf *x, size_t n, double fs, double edge_hz) {
    edge_ = edge_hz;
    const auto regions = [&](std::optional<float> gapFloor) {
        std::vector<WideRegion> found = find_wide_regions(db, fs, edge_hz, gapFloor);
        for (auto &r : found) {
            r.duty = band_duty(x, n, fs, r.f0_hz, r.f1_hz);
            r.frame_s = tdd_frame(x, n, fs, r.f0_hz, r.f1_hz);
        }
        return found;
    };
    normal_.cur = regions(std::nullopt);
    const auto gapFloor = gap_floor(db, x, n, fs, edge_hz);
    hasGapFloor_ = gapFloor.has_value();
    filled_.cur = hasGapFloor_ ? regions(gapFloor) : normal_.cur;
}

bool DigitalScan::wants_timing(double centre_hz) {
    // llena el paso, o casi: cortado por un solo borde tambien puede ser uno de 40
    const auto full = [](const WideRegion &r) {
        return r.snr_db >= kMinSnrDb && r.f1_hz - r.f0_hz > kMaxWidth;
    };
    const auto candidate = [](const WideRegion &r) {
        const double w = r.f1_hz - r.f0_hz;
        const bool cut = r.clip_lo || r.clip_hi;  // la otra parte, en el paso vecino
        const bool narrow = !cut && w < kMinWidth;
        if (r.snr_db < kMinSnrDb || w > kMaxWidth || r.flat < (narrow ? kMinFlatNarrow : kMinFlatTdd)) return false;
        return !narrow || (w >= kDjiMinWidth && r.alone);
    };
    if (std::any_of(filled_.cur.begin(), filled_.cur.end(), full)) {
        FullStep &f = full_step(centre_hz);
        askedFull_ = f.skip == 0;
        if (f.skip > 0) f.skip--;
        if (askedFull_) return true;
    }
    return std::any_of(normal_.cur.begin(), normal_.cur.end(), candidate) ||
           std::any_of(filled_.cur.begin(), filled_.cur.end(), candidate);
}

DigitalScan::FullStep &DigitalScan::full_step(double centre_hz) {
    for (auto &f : fullSteps_)
        if (std::fabs(f.centre_hz - centre_hz) < 1e6) return f;
    fullSteps_.push_back({centre_hz});
    return fullSteps_.back();
}

// lo que salio al repetir un paso lleno: si era un DJI, se seguira repitiendo siempre. Una lectura mala no basta para
// dejar de mirarlo (se perderia un DJI que se esta viendo)
void DigitalScan::remember_full(double centre_hz) {
    if (!askedFull_) return;
    askedFull_ = false;
    const auto is_dji = [](const WideRegion &r) { return dji_frame(r.frame_s); };
    const bool dji = std::any_of(normal_.cur.begin(), normal_.cur.end(), is_dji) ||
                     std::any_of(filled_.cur.begin(), filled_.cur.end(), is_dji);
    FullStep &f = full_step(centre_hz);
    f.rejected = dji ? 0 : f.rejected + 1;
    if (f.rejected >= kFullRejects) f.skip = kFullSkip;
}

std::vector<DigitalSignal> DigitalScan::step_done(double centre_hz) {
    remember_full(centre_hz);
    log_blocks(normal_.cur, centre_hz);
    if (hasGapFloor_) log_blocks(filled_.cur, centre_hz, " (gap floor)");
    // gap_floor es solo para un DJI. Sin su trama (un WiFi al lado), el bloque no se une con el del paso vecino: basta
    // con que una mitad parezca continua o lleve la trama, y lo que se cuela del DJI daba un DJI o un HDZero falso
    if (hasGapFloor_) std::erase_if(filled_.cur, [](const WideRegion &r) { return !dji_frame(r.frame_s); });
    std::vector<DigitalSignal> out = merge_views(view_done(normal_, centre_hz), view_done(filled_, centre_hz));
    prevCentre_ = centre_hz;
    havePrev_ = true;
    for (const auto &s : out)
        KP_LOGI("digital: %s at %.1f MHz, %.1f MHz wide, %.1f dB", kind_code(s.kind), s.centre_hz / 1e6,
                s.width_hz / 1e6, s.snr_db);
    return out;
}

// Las senales completas de una vista: enteras en este paso o uniendolo con el anterior
std::vector<DigitalSignal> DigitalScan::view_done(View &v, double centre_hz) const {
    std::vector<Abs> now = absolute(v.cur, centre_hz);
    v.cur.clear();
    std::vector<Abs> whole;
    for (const auto &a : now)
        if (!a.clip_lo && !a.clip_hi) whole.push_back(a);
    join_halves(now, v.prev, centre_hz, whole);
    v.prev = now;
    std::vector<DigitalSignal> out;
    for (const auto &a : whole)
        if (const auto sig = accept(a)) out.push_back(*sig);
    return out;
}

// los bloques de un paso, en frecuencia absoluta (centre_hz: centro real del paso)
std::vector<DigitalScan::Abs> DigitalScan::absolute(const std::vector<WideRegion> &cur, double centre_hz) {
    std::vector<Abs> now;
    for (const auto &r : cur)
        now.push_back(Abs{centre_hz + r.f0_hz, centre_hz + r.f1_hz, r.clip_lo, r.clip_hi, r.snr_db, r.flat, r.duty,
                          r.frame_s, r.valley, r.alone, centre_hz + r.core0_hz, centre_hz + r.core1_hz});
    return now;
}

// Cortada aqui y en el paso anterior, por lados opuestos, y solapadas: una sola senal. Si ya se ve entera, a whole;
// si aqui tambien sigue por el otro lado (un paso en medio de un DJI de 40 MHz), el trozo de now pasa a ser todo lo
// visto y lo completa el paso siguiente. Mas ancha que kMaxWidth solo puede ser un DJI: con su trama en los dos, y
// sin un valle dentro (dos de 20 MHz vecinos y fuertes, con los flancos tapando el hueco). Se une entonces sin los
// hombros (core): con ellos uno de 20 MHz fuerte pareceria de 40. No basta con descartarlo, que uno de 40 de cerca
// tambien los puede llevar (uno real de 20, en todos sus bloques)
void DigitalScan::join_halves(std::vector<Abs> &now, const std::vector<Abs> &prev, double centre_hz,
                              std::vector<Abs> &whole) const {
    if (!havePrev_ || std::fabs(centre_hz - prevCentre_) > 2 * edge_) return;
    const bool up = centre_hz > prevCentre_;
    for (auto &a : now)
        for (const auto &p : prev) {
            const Abs &lo = up ? p : a, &hi = up ? a : p;
            if (!lo.clip_hi || !hi.clip_lo || (up ? p.clip_lo : p.clip_hi)) continue;
            if (std::min(lo.f1, hi.f1) - std::max(lo.f0, hi.f0) < kMinOverlap) continue;
            // plano y continuo: el de la mitad mejor. Cada mitad ve la senal junto al borde de su filtro y uno
            // de los dos pasos la tiene encima de su DC: con un VTX HDZero real en R1 el paso de 5650 MHz media
            // flat 0.6-0.8 y duty 0.5-0.9 y el de 5670 MHz 0.96 y 1.00 en cada escaneo. El WiFi sigue fuera:
            // va a rafagas en las dos mitades.
            Abs both{lo.f0, hi.f1, lo.clip_lo, hi.clip_hi, std::max(lo.snr, hi.snr), std::max(lo.flat, hi.flat),
                     std::max(lo.duty, hi.duty), lo.frame_s > 0 ? lo.frame_s : hi.frame_s, lo.valley || hi.valley,
                     false, lo.core0, hi.core1};
            const bool goesOn = both.clip_lo || both.clip_hi;
            if (goesOn || both.f1 - both.f0 > kMaxWidth) {
                const bool dji = dji_frame(lo.frame_s) && dji_frame(hi.frame_s);
                if (!dji || both.valley || lo.core1 - hi.core0 < kMinOverlap) continue;
                both.f0 = both.core0;
                both.f1 = both.core1;
            }
            if (goesOn) {
                a = both;
                break;
            }
            whole.push_back(both);
        }
}

// un bloque entero es una senal digital si es plano, destaca y (sin trama) no tiene huecos, y su ancho y su sitio
// dicen de que sistema es
std::optional<DigitalSignal> DigitalScan::accept(const Abs &a) {
    // con trama TDD regular, los huecos son de la trama (DJI: duty 0.15-0.9): no se exige continuidad, y la trama
    // ya descarta el FM analogico y el WiFi, asi que basta con menos planitud (DJI real a 1-2 m: a 30-40 dB los
    // flancos ocupan ~2 MHz por lado y el multitrayecto abomba el bloque ~11 dB; flat 0.34-0.99)
    // Solo con la trama de DJI: el FM analogico tambien puede dar un "periodo" (el contenido de la imagen; un VTX
    // real en R4 daba 1.0-1.3 ms con flat 0.14-0.38), asi que cualquier otra trama tiene que ser plana como siempre
    const bool tdd = a.frame_s > 0;
    const bool dji = dji_frame(a.frame_s);
    const float min_flat = dji ? min_flat_dji(a.f1 - a.f0) : kMinFlat;
    if (dji && a.f1 - a.f0 < kMinWidth && !a.alone) return std::nullopt;
    if (a.snr < kMinSnrDb || a.flat < min_flat || (!tdd && a.duty < kMinDuty)) return std::nullopt;
    DigitalSignal s;
    s.centre_hz = (a.f0 + a.f1) / 2;
    s.width_hz = a.f1 - a.f0;
    s.snr_db = a.snr;
    s.kind = classify(s.centre_hz, s.width_hz, a.frame_s);
    if (s.kind == Kind::None) return std::nullopt;
    return s;
}

}  // namespace kpx
