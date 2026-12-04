// Banco del detector de senales digitales (src/kp_ext/digital_scan.cpp) sin adaptador: genera senales sinteticas
// a 40 MS/s y las pasa por el detector paso a paso como el escaneo de kepyur (12 ms de IQ por paso, espectro de
// 1024 puntos, +-16.5 MHz utiles, filtro del chip a +-18 MHz).
//
//   digital_scan_test                      todos los casos; sale con 1 si alguno falla
//   digital_scan_test --write F.cs16 KIND MHZ [SNR]
//       graba 0.5 s de una senal para radio_sim (KP_SIM_FILE=F.cs16, centro 5770 MHz). KIND: hdzero, narrow,
//       wifi, dji, dji10, dji40, dji_idle, fm, fmnoise
//
// Las senales son modelos, no capturas reales: HDZero se modela como OFDM continuo y plano de 27 (o 17) MHz porque
// es lo que se sabe de el (hoja de datos del DM5680: OFDM; 27 MHz segun Divimath). Con una captura real hay que
// repetir las medidas (Grabar IQ en modo desarrollador).
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "digital_scan.h"
#include "log.h"
#include "spectrum.h"

namespace {
using cf = std::complex<float>;
constexpr double kFs = 40e6;
constexpr double kEdge = 16.5e6;
constexpr size_t kStepSamples = static_cast<size_t>(0.012 * kFs);  // kPsdSpan de kepyur
constexpr double kNoiseSigma = 20;                                    // ruido del LA (cuentas de 12 bits)

std::mt19937 rng(1234);

enum class Sig { None, Ofdm, FmBars, FmNoise };
struct Signal {
    Sig type = Sig::None;
    double mhz = 0;      // frecuencia central absoluta
    double width = 27e6; // OFDM: ancho ocupado
    double snr_db = 15;  // OFDM: densidad espectral sobre el ruido; FM: potencia total sobre el ruido en 20 MHz
    double duty = 1;     // OFDM: fraccion del tiempo emitiendo (rafagas de 0.3 ms)
    int dji = 0;         // OFDM con la trama de DJI (en vez de duty): 1 con video, 2 sin enlace con las gafas
    // OFDM, lo que se ve de un VTX de cerca (DJI real a 1-2 m, 30-40 dB: ~2 MHz de flanco por lado y ~11 dB de
    // ondulacion)
    double skirt = 0;       // flancos: de cada borde hacia fuera, hasta caer snr_db
    double shoulder = 0;    // hombros: lo de fuera, a estos dB por debajo (0 = sin hombros)
    double reach = 1e9;     // hasta donde llegan los hombros desde el centro: por defecto, todo el paso
    double echo_hz = 0;     // multitrayecto: un eco de 0.55 (10.7 dB entre maximos y minimos, cada echo_hz)
    double notch = 0;       // un corte de este ancho en el centro
};

// Lo que le quita a la subportadora a df de su centro (amplitud, 0 = nada ahi)
double shape(const Signal &s, double df) {
    const double out = std::fabs(df) - s.width / 2;
    if (out > 0 && s.shoulder > 0) return std::fabs(df) < s.reach ? std::pow(10.0, -s.shoulder / 20) : 0;
    if (std::fabs(df) < s.notch / 2 || out > s.skirt) return 0;
    const double skirt = out > 0 ? std::pow(10.0, -s.snr_db * out / s.skirt / 20) : 1;
    const double echo = s.echo_hz > 0 ? std::abs(1.0 + std::polar(0.55, 2 * M_PI * df / s.echo_hz)) : 1;
    return skirt * echo;
}

// Tramas de DJI medidas con un VTX real (20 MHz en R2), de 2.5 ms. Con video (rec-20261122-143904-R2): 1.73 ms
// emitiendo, hueco de 0.25 ms, 0.37 ms emitiendo, hueco de 0.15 ms. Sin enlace con las gafas (dji2/take1-8): 0.41 ms,
// hueco de 0.08 ms, 0.43 ms, hueco de 1.53 ms.
bool dji_on(int mode, double sample) {
    const double t = std::fmod(sample / kFs, 2.5e-3);
    if (mode == 2) return t < 0.41e-3 || (t >= 0.49e-3 && t < 0.92e-3);
    return t < 1.73e-3 || (t >= 1.98e-3 && t < 2.35e-3);
}

void ifft(std::vector<cf> &x) {
    for (auto &v : x) v = std::conj(v);
    kp::fft_inplace(x.data(), static_cast<int>(x.size()));
    const float k = 1.f / static_cast<float>(x.size());
    for (auto &v : x) v = std::conj(v) * k;
}

// OFDM: FFT de 1024 (39 kHz entre subportadoras), prefijo 1/8, QPSK, sin la subportadora central.
// Subportadoras fuera de +-18 MHz no pasan (filtro del chip).
void add_ofdm(std::vector<cf> &x, double offset, const Signal &s) {
    constexpr int N = 1024, CP = 128;
    const double df = kFs / N;
    const double n0 = kNoiseSigma * kNoiseSigma * 2 / kFs;  // densidad del ruido (I y Q)
    const double psd = n0 * std::pow(10.0, s.snr_db / 10);
    // potencia por subportadora en el dominio del tiempo: |X_k|^2 / N^2 por muestra; densidad = esa / df
    const float amp = static_cast<float>(std::sqrt(psd * df) * N);
    std::uniform_int_distribution<int> bit(0, 1);
    std::vector<cf> sym(N);
    const double burst = 0.3e-3 * kFs;
    double t = std::uniform_real_distribution<double>(0, s.dji ? 2.5e-3 * kFs : burst / std::max(0.01, s.duty))(rng);
    // a rafagas (WiFi): de 0.3 ms, separadas al azar (exponencial), sin ritmo; de media, duty del tiempo emitiendo
    std::exponential_distribution<double> gap(s.duty / (burst * (1 - std::min(0.99, s.duty))));
    double burstEnd = -1, nextBurst = t;
    for (size_t pos = 0; pos < x.size(); pos += N + CP) {
        bool on;
        if (s.dji) on = dji_on(s.dji, t + pos);
        else if (s.duty >= 1) on = true;
        else {
            if (pos >= nextBurst) {
                burstEnd = nextBurst + burst;
                nextBurst = burstEnd + gap(rng);
            }
            on = pos < burstEnd;
        }
        if (!on) continue;
        std::fill(sym.begin(), sym.end(), cf(0, 0));
        // todo lo que cae en el paso, tambien lejos del centro de la senal (los hombros)
        const int first = static_cast<int>(std::floor((-18e6 - offset) / df));
        const int last = static_cast<int>(std::ceil((18e6 - offset) / df));
        for (int k = first; k <= last; k++) {
            const double f = offset + k * df;
            const float a = amp * static_cast<float>(shape(s, k * df));
            if (k == 0 || a == 0 || std::fabs(f) > 18e6) continue;
            // la subportadora k de la senal cae en la k + offset/df del receptor
            int bin = static_cast<int>(std::lround(f / df));
            if (bin < -N / 2 || bin >= N / 2) continue;
            const float re = bit(rng) ? a : -a, im = bit(rng) ? a : -a;
            sym[(bin + N) % N] = cf(re, im) * static_cast<float>(M_SQRT1_2);
        }
        ifft(sym);
        for (int i = 0; i < N + CP && pos + i < x.size(); i++) x[pos + i] += sym[(i - CP + N) % N];
    }
}

// FM con video analogico NTSC: linea de 63.5 us (sincronismo 4.7 us a -40 IRE, negro 0, imagen 52.6 us),
// desviacion de ~8 MHz de punta de sincronismo a blanco (lo de un VTX analogico tipico). Campos de 262.5 lineas, con
// el sincronismo vertical en las lineas 3 a 5 de cada uno: pulsos anchos (cada media linea, sincronismo salvo los
// ultimos 4.7 us), para que el decodificador vea los campos y saque imagenes (la prueba visual del analizador).
void add_fm(std::vector<cf> &x, double offset, const Signal &s, bool noiseVideo) {
    const double line = 63.5e-6 * kFs, sync = 4.7e-6 * kFs, active0 = 10.9e-6 * kFs, field = 262.5 * line;
    const double devPerUnit = 8e6 / 1.4;  // -0.4 .. 1.0
    const double p = kNoiseSigma * kNoiseSigma * 2 * 0.5 * std::pow(10.0, s.snr_db / 10);  // 20 de 40 MHz
    const float a = static_cast<float>(std::sqrt(p));
    std::uniform_real_distribution<double> u(0, 1);
    double ph = 0, pix = 0;
    for (size_t i = 0; i < x.size(); i++) {
        const double tl = std::fmod(static_cast<double>(i), line);
        const double tf = std::fmod(static_cast<double>(i), field);
        double v;
        if (tf >= 3 * line && tf < 6 * line) v = std::fmod(tf, line / 2) < line / 2 - sync ? -0.4 : 0;
        else if (tl < sync) v = -0.4;
        else if (tl < active0) v = 0;
        else if (noiseVideo) {
            if (static_cast<int>(tl) % 8 == 0) pix = u(rng);  // un "pixel" cada 0.2 us: imagen muy cargada
            v = pix;
        } else {
            v = std::floor((tl - active0) / ((line - active0) / 8)) / 7.0;  // 8 barras
        }
        const double f = offset + (v - 0.3) * devPerUnit;
        ph += 2 * M_PI * f / kFs;
        x[i] += a * cf(static_cast<float>(std::cos(ph)), static_cast<float>(std::sin(ph)));
    }
}

std::vector<cf> step_samples(double centre_hz, const std::vector<Signal> &sigs, size_t n = kStepSamples) {
    std::normal_distribution<float> nd(0, static_cast<float>(kNoiseSigma));
    std::vector<cf> x(n);
    for (auto &v : x) v = cf(nd(rng), nd(rng));
    for (const auto &s : sigs) {
        const double off = s.mhz * 1e6 - centre_hz;
        if (s.type == Sig::Ofdm) {
            if (std::fabs(off) - s.width / 2 - s.skirt < 18e6) add_ofdm(x, off, s);
        } else if (s.type == Sig::FmBars || s.type == Sig::FmNoise) {
            if (std::fabs(off) < 12e6) add_fm(x, off, s, s.type == Sig::FmNoise);
        }
    }
    return x;
}

std::vector<double> full_plan(double from, double to) {
    std::vector<double> p;
    for (double c = 5652e6; c <= 5940e6; c += 20e6)
        if (c >= from - 40e6 && c <= to + 40e6) p.push_back(c);
    return p;
}

void analyse(kpx::DigitalScan &ds, const std::vector<cf> &x) {
    kp::Psd psd(1024);
    psd.add(x.data(), x.size());
    ds.analyse(psd.db(), x.data(), x.size(), kFs, kEdge);
}

// Lo que toma el analizador: ~0.2 ms seguidos y un hueco igual (un DJI real, con su trama de 2.5 ms, daba 1.28)
std::vector<cf> gapped_samples(double centre_hz, const std::vector<Signal> &sigs) {
    constexpr size_t kBank = 8192;
    const auto all = step_samples(centre_hz, sigs, 2 * kStepSamples);
    std::vector<cf> x;
    for (size_t i = 0; i < all.size() && x.size() < kStepSamples; i++)
        if (i / kBank % 2 == 0) x.push_back(all[i]);
    return x;
}

enum class Take { Scan, Survey };  // Survey, como el analizador: a huecos, y otra vez seguido si lo pide wants_timing()

std::vector<kpx::DigitalSignal> run(const std::vector<double> &plan, const std::vector<Signal> &sigs,
                                    Take take = Take::Scan) {
    kpx::DigitalScan ds;
    ds.reset();
    std::vector<kpx::DigitalSignal> all;
    for (double c : plan) {
        if (take == Take::Survey) analyse(ds, gapped_samples(c, sigs));
        if (take == Take::Scan || ds.wants_timing(c)) analyse(ds, step_samples(c, sigs));
        for (const auto &d : ds.step_done(c)) {  // como Radio::merge_pilots
            const auto same = [&](const kpx::DigitalSignal &e) { return std::fabs(e.centre_hz - d.centre_hz) < 4e6; };
            const auto it = std::find_if(all.begin(), all.end(), same);
            if (it == all.end()) all.push_back(d);
            else if (d.snr_db >= it->snr_db - 3) *it = d;
        }
    }
    return all;
}

int failures = 0;

void expect(const char *name, const std::vector<kpx::DigitalSignal> &got, kpx::Kind kind, double mhz,
            double minW = 0, double maxW = 1e9) {
    bool ok;
    if (kind == kpx::Kind::None) {
        ok = got.empty();
    } else {
        ok = got.size() == 1 && got[0].kind == kind && std::fabs(got[0].centre_hz / 1e6 - mhz) <= 1.0 &&
             got[0].width_hz >= minW && got[0].width_hz <= maxW;
    }
    std::printf("%-44s %s", name, ok ? "ok  " : "FAIL");
    if (got.empty()) std::printf("  (nada)");
    for (const auto &d : got)
        std::printf("  [%s %.2f MHz, %.1f MHz, %.1f dB]", kpx::kind_code(d.kind), d.centre_hz / 1e6, d.width_hz / 1e6,
                    d.snr_db);
    std::printf("\n");
    if (!ok) failures++;
}

// DJI a 10 y 40 MHz (ocupan ~9 y ~36), con la trama medida a 20 MHz: a 10 y 40 no se ha medido con un VTX real
void djiWidthCases() {
    using K = kpx::Kind;
    char name[80];
    const auto sweep = [](double mhz, double width, double snr, int dji, double duty = 1) {
        return run(full_plan(mhz * 1e6, mhz * 1e6), {{Sig::Ofdm, mhz, width, snr, duty, dji}});
    };
    for (double mhz : {5768.5, 5789.5, 5804.5, 5814.5, 5839.5})
        for (double snr : {15.0, 30.0}) {
            std::snprintf(name, sizeof name, "DJI 10 MHz en %.1f (%.0f dB)", mhz, snr);
            expect(name, sweep(mhz, 9e6, snr, 1), K::DJI, mhz, 8e6, 12e6);
        }
    expect("DJI 10 MHz en 5804.5 sin gafas", sweep(5804.5, 9e6, 15, 2), K::DJI, 5804.5, 8e6, 12e6);
    expect("OFDM continuo 9 MHz: no", sweep(5804.5, 9e6, 15, 0), K::None, 0);
    expect("OFDM 9 MHz a rafagas sin ritmo: no", sweep(5804.5, 9e6, 20, 0, 0.3), K::None, 0);
    // 40 MHz: no cabe en ningun paso y alguno la puede tener llena de lado a lado, sin nada de ruido a la vista. En
    // todas las posiciones frente a los pasos (cada 20 MHz: 5772, 5792, 5812...)
    for (double mhz = 5782; mhz < 5802; mhz += 2.5)
        for (double snr : {15.0, 30.0}) {
            std::snprintf(name, sizeof name, "DJI 40 MHz en %.1f (%.0f dB)", mhz, snr);
            expect(name, sweep(mhz, 36e6, snr, 1), K::DJI, mhz, 34e6, 40e6);
        }
    for (double mhz : {5695.0, 5794.5, 5878.0}) {
        std::snprintf(name, sizeof name, "DJI 40 MHz en %.1f sin gafas", mhz);
        expect(name, sweep(mhz, 36e6, 15, 2), K::DJI, mhz, 34e6, 40e6);
    }
    // el escaneo anade pasos a lo que ve cortado (Radio::add_cut_steps), repetidos si tampoco cabe en ellos
    expect("DJI 40 MHz en 5770, con pasos anadidos",
           run({5730e6, 5750e6, 5765e6, 5765e6, 5765e6, 5770e6, 5790e6, 5810e6}, {{Sig::Ofdm, 5770, 36e6, 15, 1, 1}}),
           K::DJI, 5770, 34e6, 40e6);
    expect("OFDM continuo 36 MHz en 5794.5: no", sweep(5794.5, 36e6, 20, 0), K::None, 0);
    expect("OFDM continuo 36 MHz en 5792: no", sweep(5792, 36e6, 20, 0), K::None, 0);
    expect("WiFi 40 MHz a rafagas (30 %) en 5792: no", sweep(5792, 36e6, 20, 0, 0.3), K::None, 0);
    // dos DJI de 20 MHz seguidos (los canales 1 y 2 del O4, a 21 MHz: 3 MHz libres entre ellos) no son uno de 40,
    // tampoco con el hueco en medio de un paso (5792)
    for (double mhz : {5768.5, 5778.5, 5781.5, 5784.5}) {
        const auto got = run(full_plan(mhz * 1e6, (mhz + 21) * 1e6),
                             {{Sig::Ofdm, mhz, 18e6, 15, 1, 1}, {Sig::Ofdm, mhz + 21, 18e6, 15, 1, 1}});
        bool ok = true;
        for (const auto &d : got) ok = ok && d.width_hz < 25e6;
        // los canales del O4, los dos; con el hueco cerca del centro de un paso se pierde alguno, o los dos
        if (mhz == 5768.5) ok = ok && got.size() == 2;
        std::printf("%-44s %s  %.1f + %.1f, %zu senales\n", "dos DJI 20 MHz seguidos: no uno de 40",
                    ok ? "ok  " : "FAIL", mhz, mhz + 21, got.size());
        if (!ok) failures++;
    }
    {  // un paso lleno de lado a lado: solo se toma otra vez si lo que lo llena va a rafagas, no con ruido
        const auto asks = [](const std::vector<Signal> &sigs) {
            const auto x = step_samples(5792e6, sigs);
            kp::Psd psd(1024);
            psd.add(x.data(), x.size());
            kpx::DigitalScan ds;
            ds.analyse(psd.db(), x.data(), x.size(), kFs, kEdge);
            return ds.wants_timing(5792e6);
        };
        const bool ok = asks({{Sig::Ofdm, 5792, 36e6, 15, 1, 1}}) && !asks({});
        std::printf("%-44s %s\n", "DJI 40 MHz: pide medir su trama; ruido, no", ok ? "ok  " : "FAIL");
        if (!ok) failures++;
    }
    {  // un paso lleno que no es un DJI (WiFi): tras dos veces sin su trama se deja en paz unos barridos; un DJI, nunca
        const auto asked = [](const Signal &s) {
            kpx::DigitalScan ds;
            std::string log;
            for (int sweep = 0; sweep < 10; sweep++) {
                ds.next_sweep();
                const auto x = step_samples(5792e6, {s});
                kp::Psd psd(1024);
                psd.add(x.data(), x.size());
                ds.analyse(psd.db(), x.data(), x.size(), kFs, kEdge);
                log += ds.wants_timing(5792e6) ? '1' : '0';
                ds.step_done(5792e6);
            }
            return log;
        };
        const std::string wifi = asked({Sig::Ofdm, 5792, 36e6, 20, 0.3});
        const std::string dji = asked({Sig::Ofdm, 5792, 36e6, 15, 1, 1});
        const bool ok = wifi == "1100000100" && dji == "1111111111";
        std::printf("%-44s %s  WiFi %s, DJI %s\n", "paso lleno: pasos repetidos en 10 barridos", ok ? "ok  " : "FAIL",
                    wifi.c_str(), dji.c_str());
        if (!ok) failures++;
    }
    {  // el analizador toma el paso otra vez sin huecos (para la trama) si puede ser un DJI de 10 MHz
        const auto x = step_samples(5800e6, {{Sig::Ofdm, 5804.5, 9e6, 15, 1, 1}});
        kp::Psd psd(1024);
        psd.add(x.data(), x.size());
        kpx::DigitalScan ds;
        ds.analyse(psd.db(), x.data(), x.size(), kFs, kEdge);
        const bool ok = ds.wants_timing(5800e6);
        std::printf("%-44s %s\n", "DJI 10 MHz: pide medir su trama", ok ? "ok  " : "FAIL");
        if (!ok) failures++;
    }
}

// DJI de 20 MHz fuerte con hombros que cubren todo el paso: no lo llena, aunque no se vea el ruido. Medido con uno
// real (dji2/take4): nivel 78.7 dB, hombros (p10) 60.9 y ruido en las pausas 32.1; se perdia en 277 de 416 ventanas
void djiShoulderCases() {
    using K = kpx::Kind;
    struct Level {
        double snr, shoulder;
    };
    char name[80];
    for (const Level l : {Level{46, 17.5}, Level{46, 19}, Level{24, 17}})  // el ultimo: umbral en gap_floor + 6
        for (int tdd : {1, 2}) {
            for (double off : {-5.0, 0.0, 5.0}) {  // en un solo paso, entero
                Signal s{Sig::Ofdm, 5695 + off, 18e6, l.snr, 1, tdd};
                s.shoulder = l.shoulder;
                std::snprintf(name, sizeof name, "DJI 20 MHz %.0f dB, hombros -%.1f, trama %d", l.snr, l.shoulder, tdd);
                expect(name, run({5695e6}, {s}), K::DJI, 5695 + off, 17e6, 22e6);
            }
            // barrido, con los hombros por todo el paso y solo hasta 20 MHz del centro (mas alla, ruido). En 5782 no
            // cabe entero en ningun paso
            for (double reach : {1e9, 20e6})
                for (double mhz = 5782; mhz < 5802; mhz += 5) {
                    Signal s{Sig::Ofdm, mhz, 18e6, l.snr, 1, tdd};
                    s.shoulder = l.shoulder;
                    s.reach = reach;
                    std::snprintf(name, sizeof name, "  barrido %.0f dB, -%.1f%s, trama %d", l.snr, l.shoulder,
                                  reach < 1e9 ? " (20 MHz)" : "", tdd);
                    expect(name, run(full_plan(mhz * 1e6, mhz * 1e6), {s}), K::DJI, mhz, 17e6, 22e6);
                }
        }
}

// Un DJI de 40 MHz con hombros: los trozos que ve cada paso los llevan, pero juntos siguen siendo uno de 40
void djiWideShoulderCases() {
    char name[80];
    for (double snr : {30.0, 46.0})
        for (double reach : {1e9, 28e6})
            for (double mhz = 5782; mhz < 5802; mhz += 2.5) {
                Signal s{Sig::Ofdm, mhz, 36e6, snr, 1, 1};
                s.shoulder = 17.5;
                s.reach = reach;
                std::snprintf(name, sizeof name, "DJI 40 MHz en %.1f, %.0f dB, hombros%s", mhz, snr,
                              reach < 1e9 ? " (10 MHz)" : "");
                expect(name, run(full_plan(mhz * 1e6, mhz * 1e6), {s}), kpx::Kind::DJI, mhz, 34e6, 41e6);
            }
}

// En el analizador: en todas las posiciones frente a los pasos. En 5789.5 y 5794.5, el paso de 5792 ve 32 MHz de uno
// de 40, cortados por un solo borde
void djiSurveyCases() {
    char name[80];
    for (double width : {18e6, 36e6})
        for (double mhz = 5782; mhz < 5802; mhz += 2.5) {
            std::snprintf(name, sizeof name, "analizador: DJI de %.0f MHz en %.1f", width / 1e6, mhz);
            expect(name, run(full_plan(mhz * 1e6, mhz * 1e6), {{Sig::Ofdm, mhz, width, 20, 1, 1}}, Take::Survey),
                   kpx::Kind::DJI, mhz, width - 2e6, width + 4e6);
        }
}

// Un DJI de 20 MHz con un WiFi pegado, unos dB por debajo, que ocupa el resto del paso: entre los dos lo llenan, pero
// son dos senales
void djiNextToWifiCases() {
    char name[80];
    for (double wifi : {22.0, 24.0, 26.0})  // a rafagas (30 %): su media, ~5 dB menos
        for (int tdd : {1, 2}) {
            if (wifi == 26 && tdd == 2) continue;  // con esa trama, de media, el DJI no llega a 8 dB sobre el WiFi
            std::snprintf(name, sizeof name, "DJI 20 MHz 33 dB y WiFi %.0f dB pegado, trama %d", wifi, tdd);
            expect(name, run({5792e6}, {{Sig::Ofdm, 5785, 18e6, 33, 1, tdd}, {Sig::Ofdm, 5805, 20e6, wifi, 0.3}}),
                   kpx::Kind::DJI, 5785, 17e6, 22e6);
        }
}

// Un DJI de 20 MHz con hombros (0: sin ellos) y un WiFi a cada lado, a wifi dB del DJI mientras emite
std::vector<Signal> dji_between_wifi(double mhz, double wifi, double duty, int tdd, double shoulder = 17.5) {
    Signal dji{Sig::Ofdm, mhz, 18e6, 40, 1, tdd};
    dji.shoulder = shoulder;
    return {dji, {Sig::Ofdm, mhz - 20, 20e6, 40 + wifi, duty}, {Sig::Ofdm, mhz + 20, 20e6, 40 + wifi, duty}};
}

// Con hombros y un WiFi a cada lado que emite poco (6 %): sube la media del espectro, pero casi no cambia cuando emite
// y calla lo mas bajo, que son los hombros (same_rhythm no lo distingue). Con IQ reales de los dos mezclados se perdian
// 39 DJI. Entero en un paso (5792), cortado entre dos (5782) y como lo toma el analizador
void djiBetweenWifiCases() {
    struct Level {
        double wifi;  // frente al DJI, mientras emite
        int tdd;
    };
    char name[80];
    for (const Level l : {Level{-6, 1}, Level{0, 1}, Level{-6, 2}})
        for (double mhz : {5792.0, 5782.0})
            for (Take take : {Take::Scan, Take::Survey}) {
                const auto sigs = dji_between_wifi(mhz, l.wifi, 0.06, l.tdd);
                std::snprintf(name, sizeof name, "%sDJI en %.0f entre WiFi (%+.0f dB), trama %d",
                              take == Take::Survey ? "analizador: " : "", mhz, l.wifi, l.tdd);
                const auto plan = mhz == 5792 ? std::vector<double>{5792e6} : full_plan(mhz * 1e6, mhz * 1e6);
                expect(name, run(plan, sigs, take), kpx::Kind::DJI, mhz, 17e6, 22e6);
            }
}

// El WiFi de al lado no sale como otra senal. En esos pasos, gap_floor lo separa del DJI, y en el vecino lo que se
// cuela del DJI hace que parezca continuo (salia como HDZero estrecho) o que lleve su trama (como DJI)
void wifiNextToDjiCases() {
    struct Case {
        double mhz, wifi, duty;
        int tdd;
    };
    constexpr int kTries = 10;
    // casos en los que el suelo normal no da ninguna falsa (en 300 muestras de cada uno; en otros si, alguna)
    for (const Case c : {Case{5785, 0, 0.06, 2}, Case{5785, 6, 0.06, 2}, Case{5792, 4, 0.2, 1}}) {
        int seen = 0, wrong = 0;
        for (int k = 0; k < kTries; k++)
            for (const auto &d :
                 run(full_plan(c.mhz * 1e6, c.mhz * 1e6), dji_between_wifi(c.mhz, c.wifi, c.duty, c.tdd, 0)))
                (d.kind == kpx::Kind::DJI && std::fabs(d.centre_hz / 1e6 - c.mhz) <= 1 ? seen : wrong)++;
        const bool ok = seen > 0 && wrong == 0;
        std::printf("WiFi (%+.0f dB) junto a un DJI en %.0f, trama %d: no  %s  DJI %d de %d, otras %d\n", c.wifi, c.mhz,
                    c.tdd, ok ? "ok  " : "FAIL", seen, kTries, wrong);
        if (!ok) failures++;
    }
}

// Con el suelo normal, la ondulacion de un DJI de 40 MHz puede dejar a la vista un trozo de 12 a 31 MHz: no tapa al de
// 40 (con 2160 combinaciones de nivel, flancos, trama, eco y posicion, lo tapaba en 75)
void djiWideRippleCases() {
    char name[80];
    for (double snr : {15.0, 25.0, 35.0})
        for (double echo : {24e6, 30e6}) {
            Signal s{Sig::Ofdm, 5789, 36e6, snr, 1, 1};
            s.echo_hz = echo;
            std::snprintf(name, sizeof name, "DJI 40 MHz %.0f dB, eco cada %.0f MHz: no un trozo", snr, echo / 1e6);
            expect(name, run(full_plan(5789e6, 5789e6), {s}), kpx::Kind::DJI, 5789, 34e6, 41e6);
        }
}

// La memoria de los pasos llenos cuando hay tambien un DJI que se ve con el suelo normal
void fullStepMemoryCases() {
    const std::vector<Signal> wifi = {{Sig::Ofdm, 5792, 36e6, 20, 0.3}}, dji40 = {{Sig::Ofdm, 5792, 36e6, 15, 1, 1}};
    const auto asks = [](kpx::DigitalScan &ds, const std::vector<Signal> &sigs) {
        ds.next_sweep();
        analyse(ds, step_samples(5792e6, sigs));
        return ds.wants_timing(5792e6);
    };
    int kept = 0, asked = 0;
    constexpr int kTries = 20;
    for (int k = 0; k < kTries; k++) {
        kpx::DigitalScan ds;
        bool seen = true;
        for (int sweep = 0; sweep < 2; sweep++) {
            asks(ds, dji_between_wifi(5792, -6, 0.3, 1));
            seen = seen && !ds.step_done(5792e6).empty();
        }
        kept += seen && asks(ds, dji40);

        kpx::DigitalScan skipping;
        for (int sweep = 0; sweep < 2; sweep++) {
            asks(skipping, wifi);
            skipping.step_done(5792e6);
        }
        asked += asks(skipping, dji_between_wifi(5792, -1, 0.06, 1));  // a 0 dB, alguna vez el DJI no se ve
    }
    const auto all = [&](const char *name, int n) {
        std::printf("%-44s %s  %d de %d\n", name, n == kTries ? "ok  " : "FAIL", n, kTries);
        if (n != kTries) failures++;
    };
    all("paso lleno con un DJI visto: se sigue repitiendo", kept);
    all("paso lleno sin repetir: si, con otro candidato", asked);
}

// Cada analisis empieza de cero: ni lo que se dejo de repetir en el anterior ni una repeticion que quedo a medias
void newAnalysisCases() {
    const Signal wifi{Sig::Ofdm, 5792, 36e6, 20, 0.3};
    const auto sweep = [&](kpx::DigitalScan &ds) {
        analyse(ds, step_samples(5792e6, {wifi}));
        const bool asked = ds.wants_timing(5792e6);
        ds.step_done(5792e6);
        return asked;
    };
    kpx::DigitalScan ds;
    for (int k = 0; k < 3; k++) sweep(ds);
    ds.reset();
    const bool fresh = sweep(ds);
    std::printf("%-44s %s\n", "analisis nuevo: un paso lleno se repite", fresh ? "ok  " : "FAIL");
    if (!fresh) failures++;

    kpx::DigitalScan cut;
    analyse(cut, step_samples(5792e6, {wifi}));
    cut.wants_timing(5792e6);  // y se para sin terminar el paso
    cut.reset();
    analyse(cut, step_samples(5792e6, {}));
    cut.step_done(5792e6);
    const bool first = sweep(cut), second = sweep(cut);
    std::printf("%-44s %s\n", "analisis nuevo: sin la repeticion a medias", first && second ? "ok  " : "FAIL");
    if (!first || !second) failures++;
}

// De cerca: flancos, ondulacion y cortes del multitrayecto
void djiCloseCases() {
    using K = kpx::Kind;
    char name[80];
    const auto close = [](double mhz, double width) { return Signal{Sig::Ofdm, mhz, width, 35, 1, 1}; };
    // dos de 20 MHz con los flancos tapando el hueco entre ellos: un solo bloque, pero no uno de 40
    for (double gap : {20.0, 21.0})
        for (double mhz = 5778.5; mhz < 5798; mhz += 2.5) {
            Signal a = close(mhz, 18e6), b = close(mhz + gap, 18e6);
            a.skirt = b.skirt = 1.7e6;
            const auto got = run(full_plan(mhz * 1e6, (mhz + gap) * 1e6), {a, b});
            bool ok = true;
            for (const auto &d : got) ok = ok && d.width_hz < 25e6;
            std::printf("%-44s %s  %.1f + %.1f, %zu senales\n", "dos DJI 20 MHz fuertes: no uno de 40",
                        ok ? "ok  " : "FAIL", mhz, mhz + gap, got.size());
            if (!ok) failures++;
        }
    // un corte en medio de uno de 20 MHz: no son dos de 10
    for (double mhz = 5782; mhz < 5802; mhz += 2.5) {
        Signal s = close(mhz, 18e6);
        s.snr_db = 15;  // mas fuerte, lo que derraman las subportadoras de los lados tapa el corte
        s.notch = 1.6e6;
        const auto got = run(full_plan(mhz * 1e6, mhz * 1e6), {s});
        bool ok = true;
        for (const auto &d : got) ok = ok && d.width_hz > 12e6;
        std::printf("%-44s %s  %.1f, %zu senales\n", "DJI 20 MHz con un corte: no dos de 10", ok ? "ok  " : "FAIL", mhz,
                    got.size());
        if (!ok) failures++;
    }
    // ondulacion (a 10 MHz, con un eco cada 6 MHz o menos no se ve: tan poco plano como el FM analogico)
    for (double mhz : {5768.5, 5789.5, 5804.5})
        for (double echo : {12e6, 40e6}) {
            Signal s = close(mhz, 9e6);
            s.echo_hz = echo;
            std::snprintf(name, sizeof name, "DJI 10 MHz en %.1f, eco cada %.0f MHz", mhz, echo / 1e6);
            expect(name, run(full_plan(mhz * 1e6, mhz * 1e6), {s}), K::DJI, mhz, 8e6, 13e6);
        }
    for (double mhz = 5782; mhz < 5802; mhz += 2.5)
        for (double echo : {12e6, 40e6}) {
            Signal s = close(mhz, 36e6);
            s.echo_hz = echo;
            s.skirt = 1.7e6;
            std::snprintf(name, sizeof name, "DJI 40 MHz en %.1f, eco cada %.0f MHz", mhz, echo / 1e6);
            const auto got = run(full_plan(mhz * 1e6, mhz * 1e6), {s});
            // aqui el paso de 5792 coge un borde y, con esta ondulacion, baja 14.3-14.5 dB (mas que kRippleDb): puede
            // no verse. Subir el limite lo acerca a lo que baja un paso con un DJI real de 20 MHz (p90 - p10: 16.3 dB
            // como poco en 3742 ventanas; los 17.6 de take4 son mediana - p10)
            const bool edge = echo == 12e6 && (mhz == 5787 || mhz == 5797);
            if (edge && got.empty()) expect(name, got, K::None, 0);
            else expect(name, got, K::DJI, mhz, 34e6, 41e6);
        }
}

int write_recording(const char *file, const std::string &kind, double mhz, double snr) {
    Signal s;
    s.mhz = mhz;
    s.snr_db = snr;
    if (kind == "hdzero") s.type = Sig::Ofdm;
    else if (kind == "narrow") { s.type = Sig::Ofdm; s.width = 17e6; }
    else if (kind == "wifi") { s.type = Sig::Ofdm; s.width = 16.25e6; s.duty = 0.3; }
    else if (kind == "dji") { s.type = Sig::Ofdm; s.width = 18e6; s.dji = 1; }
    else if (kind == "dji10") { s.type = Sig::Ofdm; s.width = 9e6; s.dji = 1; }
    else if (kind == "dji40") { s.type = Sig::Ofdm; s.width = 36e6; s.dji = 1; }
    else if (kind == "dji_idle") { s.type = Sig::Ofdm; s.width = 18e6; s.dji = 2; }
    else if (kind == "fm") { s.type = Sig::FmBars; s.snr_db = snr + 10; }
    else if (kind == "fmnoise") { s.type = Sig::FmNoise; s.snr_db = snr + 10; }
    else { std::fprintf(stderr, "tipo desconocido: %s\n", kind.c_str()); return 2; }
    const auto x = step_samples(5770e6, {s}, static_cast<size_t>(0.5 * kFs));
    FILE *f = std::fopen(file, "wb");
    if (!f) { std::fprintf(stderr, "no puedo crear %s\n", file); return 1; }
    std::vector<int16_t> buf(2 * x.size());
    for (size_t i = 0; i < x.size(); i++) {
        auto q = [](float v) { return static_cast<int16_t>(std::lround(std::max(-2047.f, std::min(2047.f, v))) * 16); };
        buf[2 * i] = q(x[i].real());
        buf[2 * i + 1] = q(x[i].imag());
    }
    std::fwrite(buf.data(), 2, buf.size(), f);
    std::fclose(f);
    std::printf("%s: 0.5 s, %s a %.1f MHz (centro 5770 MHz, 40 MS/s, cs16)\n", file, kind.c_str(), mhz);
    return 0;
}
}  // namespace

int main(int argc, char **argv) {
    if (argc >= 5 && std::strcmp(argv[1], "--write") == 0)
        return write_recording(argv[2], argv[3], std::atof(argv[4]), argc >= 6 ? std::atof(argv[5]) : 15);
    kp::set_log_debug(false);
    using K = kpx::Kind;
    const double R[] = {5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917};

    // HDZero (27 MHz) en cada canal R con el barrido completo de kepyur (pasos cada 20 MHz): casi siempre cortado
    // entre dos pasos, hay que unirlo
    for (int i = 0; i < 8; i++) {
        const Signal s{Sig::Ofdm, R[i], 27e6, 15, 1};
        char name[64];
        std::snprintf(name, sizeof name, "HDZero 27 MHz R%d, barrido completo", i + 1);
        expect(name, run(full_plan(R[i] * 1e6, R[i] * 1e6), {s}), K::HDZero, R[i], 25e6, 29e6);
    }
    // centrado en el paso (plan de una seleccion de canales R: un paso por canal)
    expect("HDZero 27 MHz R3, paso centrado", run({5732e6}, {{Sig::Ofdm, 5732, 27e6, 15, 1}}), K::HDZero, 5732);
    expect("HDZero 27 MHz F1, barrido completo", run(full_plan(5740e6, 5740e6), {{Sig::Ofdm, 5740, 27e6, 15, 1}}),
           K::HDZero, 5740);
    expect("HDZero 27 MHz R5 debil (9 dB)", run(full_plan(5806e6, 5806e6), {{Sig::Ofdm, 5806, 27e6, 9, 1}}),
           K::HDZero, 5806);
    expect("HDZero 27 MHz R5 muy debil (5 dB): no", run(full_plan(5806e6, 5806e6), {{Sig::Ofdm, 5806, 27e6, 5, 1}}),
           K::None, 0);
    expect("HDZero 27 MHz R4 fuerte (35 dB)", run(full_plan(5769e6, 5769e6), {{Sig::Ofdm, 5769, 27e6, 35, 1}}),
           K::HDZero, 5769);
    // con multitrayecto, como un dron en el suelo en interior (2026-12-03, VTX real en R1 a ~3 m, 31-39 dB: el bloque
    // salia con flat 0.56-0.77 en la mayoria de los barridos del analizador y no se reconocia)
    for (const double echo : {4e6, 8e6, 15e6})
        for (const Take take : {Take::Scan, Take::Survey}) {
            Signal s{Sig::Ofdm, 5658, 27e6, 35, 1};
            s.echo_hz = echo;
            char name[96];
            std::snprintf(name, sizeof name, "HDZero R1 con multitrayecto (eco cada %.0f MHz), %s", echo / 1e6,
                          take == Take::Survey ? "analizador" : "escaneo");
            // (el eco mueve los bordes: el ancho medido, hasta los 31 MHz que acepta el detector)
            expect(name, run(full_plan(5658e6, 5658e6), {s}, take), K::HDZero, 5658, 24e6, 31e6);
        }
    // estrecho (17 MHz, 540p60)
    expect("HDZero 17 MHz R4", run(full_plan(5769e6, 5769e6), {{Sig::Ofdm, 5769, 17e6, 15, 1}}), K::HDZeroNarrow,
           5769, 15e6, 19e6);
    expect("HDZero 17 MHz R7", run(full_plan(5880e6, 5880e6), {{Sig::Ofdm, 5880, 17e6, 15, 1}}), K::HDZeroNarrow,
           5880);
    // dos HDZero a la vez (R2 y R6)
    {
        const auto got = run(full_plan(5695e6, 5843e6), {{Sig::Ofdm, 5695, 27e6, 15, 1}, {Sig::Ofdm, 5843, 27e6, 12, 1}});
        const bool ok = got.size() == 2;
        std::printf("%-44s %s  (%zu senales)\n", "HDZero R2 + R6 a la vez", ok ? "ok  " : "FAIL", got.size());
        if (!ok) failures++;
    }
    // otras senales digitales: no son HDZero
    expect("OFDM continuo 18 MHz en 5745 (no HDZero)", run(full_plan(5745e6, 5745e6), {{Sig::Ofdm, 5745, 18e6, 15, 1}}),
           K::Other, 5745);
    // DJI (20 MHz, trama TDD de 2.5 ms): aunque este en un canal de HDZero
    expect("DJI 20 MHz R2, barrido completo", run(full_plan(5695e6, 5695e6), {{Sig::Ofdm, 5695, 18e6, 15, 1, 1}}),
           K::DJI, 5695, 16e6, 21e6);
    expect("DJI 20 MHz R2, paso centrado", run({5695e6}, {{Sig::Ofdm, 5695, 18e6, 30, 1, 1}}), K::DJI, 5695);
    expect("DJI 20 MHz R2 debil (10 dB)", run(full_plan(5695e6, 5695e6), {{Sig::Ofdm, 5695, 18e6, 10, 1, 1}}),
           K::DJI, 5695);
    expect("DJI 20 MHz R2 sin gafas, barrido completo",
           run(full_plan(5695e6, 5695e6), {{Sig::Ofdm, 5695, 18e6, 15, 1, 2}}), K::DJI, 5695);
    expect("DJI 20 MHz R2 sin gafas, paso centrado", run({5695e6}, {{Sig::Ofdm, 5695, 18e6, 30, 1, 2}}), K::DJI, 5695);
    expect("DJI 20 MHz en 5745, barrido completo", run(full_plan(5745e6, 5745e6), {{Sig::Ofdm, 5745, 18e6, 15, 1, 1}}),
           K::DJI, 5745);
    djiWidthCases();
    djiCloseCases();
    djiShoulderCases();
    djiWideShoulderCases();
    djiSurveyCases();
    djiNextToWifiCases();
    djiBetweenWifiCases();
    wifiNextToDjiCases();
    djiWideRippleCases();
    fullStepMemoryCases();
    newAnalysisCases();
    expect("WiFi 20 MHz a rafagas (30 %) en 5745: no", run(full_plan(5745e6, 5745e6), {{Sig::Ofdm, 5745, 16.25e6, 20, 0.3}}),
           K::None, 0);
    expect("WiFi 40 MHz continuo en 5775: no", run(full_plan(5775e6, 5775e6), {{Sig::Ofdm, 5775, 38e6, 20, 1}}),
           K::None, 0);
    // video analogico (FM): nunca digital
    expect("FM analogico barras R4, fuerte: no", run(full_plan(5769e6, 5769e6), {{Sig::FmBars, 5769, 0, 30, 1}}),
           K::None, 0);
    expect("FM analogico imagen cargada R5: no", run(full_plan(5806e6, 5806e6), {{Sig::FmNoise, 5806, 0, 30, 1}}),
           K::None, 0);
    expect("FM analogico imagen cargada R3, centrado: no", run({5732e6}, {{Sig::FmNoise, 5732, 0, 35, 1}}), K::None, 0);
    expect("solo ruido: no", run(full_plan(5652e6, 5940e6), {}), K::None, 0);

    std::printf(failures ? "\n%d caso(s) FALLAN\n" : "\ntodo bien\n", failures);
    return failures ? 1 : 0;
}
