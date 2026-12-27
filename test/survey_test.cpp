// Medida del analizador (src/radio/survey.cpp) con IQ sinteticos, sin adaptador.
//   survey_test        todos los casos; sale con 1 si alguno falla
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "survey.h"

using namespace fpv;

namespace {
int failures = 0;
void check(bool ok, const std::string &what) {
    std::printf("%-64s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// un barrido cada kSweepS, como el RTL8812BU a 5,8 GHz
constexpr double kSweepS = 3;
void add(SurveyGrid &g, const SurveyStep &s) { g.merge(s, g.sweeps() * kSweepS); }

constexpr double kFs = 40e6, kReach = 10e6;  // cada paso mide [-10, +10) MHz (src/radio/radio.cpp)
constexpr size_t kN = 480000;  // 12 ms, como la captura de un paso del escaneo
std::mt19937 rng(1);

// ruido blanco de potencia 1 + (si amp > 0) ruido de banda ancha que ocupa todo el paso, encendido en la
// fraccion `on` del tiempo (por rodajas de 0.1 ms)
std::vector<cfs> capture(double amp, double on) {
    std::normal_distribution<float> g(0.f, std::sqrt(0.5f));
    std::vector<cfs> x(kN);
    const size_t slice = 4096;
    for (size_t i = 0; i < kN; i++) {
        x[i] = {g(rng), g(rng)};
        const bool lit = static_cast<double>((i / slice) % 10) < on * 10;  // 117 rodajas: periodo de 10
        if (amp > 0 && lit) x[i] += cfs(g(rng), g(rng)) * static_cast<float>(amp);
    }
    return x;
}

double level(const std::vector<SurveyBin> &s, double lo, double hi, float SurveyBin::*f) {
    double sum = 0;
    int n = 0;
    for (const auto &b : s)
        if (b.mhz > lo && b.mhz < hi) {
            sum += b.*f;
            n++;
        }
    return n ? sum / n : -99;
}
}  // namespace

int main() {
    // C1: un paso entero ocupado (WiFi de 80 MHz) junto a uno limpio: se ve sobre el suelo del limpio
    {
        SurveyGrid g;
        g.reset();
        for (int sweep = 0; sweep < 3; sweep++) {
            auto a = capture(0, 0);
            add(g, survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, g.reference(5700e6)));
            auto b = capture(std::sqrt(10.0), 1);  // +10 dB en todo el paso
            add(g, survey_measure(b.data(), b.size(), 5730e6, kFs, kReach, g.reference(5730e6)));
            g.end_sweep();
        }
        const auto s = g.spectrum();
        const double clean = level(s, 5690, 5710, &SurveyBin::mean_db);
        const double wifi = level(s, 5720, 5740, &SurveyBin::mean_db);
        std::printf("  limpio %.1f dB, paso ocupado %.1f dB\n", clean, wifi);
        check(std::fabs(clean) < 1.5 && wifi > 6.5 && wifi < 11.5, "un paso entero ocupado se ve (+10 dB menos la pendiente)");
    }
    // A1: rafagas el 30 % del tiempo: duty ~0.3 y pico muy por encima de la media
    {
        SurveyGrid g;
        g.reset();
        auto a = capture(0, 0);
        add(g, survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, 0));
        auto b = capture(std::sqrt(100.0), 0.3);  // +20 dB el 30 % del tiempo
        add(g, survey_measure(b.data(), b.size(), 5730e6, kFs, kReach, g.reference(5730e6)));
        g.end_sweep();
        const auto s = g.spectrum();
        const double duty = level(s, 5720, 5740, &SurveyBin::duty);
        const double mean = level(s, 5720, 5740, &SurveyBin::mean_db);
        const double peak = level(s, 5720, 5740, &SurveyBin::peak_db);
        std::printf("  rafagas: duty %.2f, media %.1f dB, pico %.1f dB\n", duty, mean, peak);
        check(duty > 0.25 && duty < 0.35, "rafagas al 30 %: duty ~0.3");
        check(peak - mean > 6, "rafagas: el pico supera la media en mas de 6 dB");
        const double dclean = level(s, 5690, 5710, &SurveyBin::duty);
        check(dclean < 0.02, "paso limpio: duty ~0");
    }
    // A2: lo que se va deja de contar (media deslizante, pico que se apaga)
    {
        SurveyGrid g;
        g.reset();
        auto a = capture(0, 0);
        auto b = capture(std::sqrt(100.0), 0.3);
        auto c = capture(0, 0);
        add(g, survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, 0));
        add(g, survey_measure(b.data(), b.size(), 5730e6, kFs, kReach, g.reference(5730e6)));
        g.end_sweep();
        for (int sweep = 0; sweep < int(3 * SurveyGrid::kMemoryS / kSweepS); sweep++) {
            add(g, survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, g.reference(5700e6)));
            add(g, survey_measure(c.data(), c.size(), 5730e6, kFs, kReach, g.reference(5730e6)));
            g.end_sweep();
        }
        const auto s = g.spectrum();
        const double mean = level(s, 5720, 5740, &SurveyBin::mean_db);
        const double duty = level(s, 5720, 5740, &SurveyBin::duty);
        std::printf("  tras %d barridos sin rafagas: media %.1f dB, duty %.3f, pico %.1f dB\n",
                    int(3 * SurveyGrid::kMemoryS / kSweepS), mean, duty, level(s, 5720, 5740, &SurveyBin::peak_db));
        check(mean < 1.5 && duty < 0.02, "una rafaga que se fue deja de contar en ~1 min");
    }
    // suelo propio del chip que sube poco a poco (0.8 dB por paso, como el 8812BU de 5950 a 5640 MHz): plano
    {
        SurveyGrid g;
        g.reset();
        for (int sweep = 0; sweep < 3; sweep++) {
            for (int st = 0; st < 10; st++) {
                const double c = 5650e6 + st * 30e6;
                auto x = capture(0, 0);
                const float gain = static_cast<float>(std::pow(10.0, 0.8 * (10 - st) / 20));
                for (auto &v : x) v *= gain;
                add(g, survey_measure(x.data(), x.size(), c, kFs, kReach, g.reference(c)));
            }
            g.end_sweep();
        }
        const auto s = g.spectrum();
        double worst = 0, duty = 0;
        for (const auto &b : s) {
            worst = std::max(worst, static_cast<double>(b.mean_db));
            duty = std::max(duty, static_cast<double>(b.duty));
        }
        std::printf("  suelo con pendiente de 8 dB: peor media %.1f dB, duty max %.2f\n", worst, duty);
        check(worst < 1.5 && duty < 0.05, "la pendiente del suelo del chip no parece interferencia");
    }
    // DC y bordes fuera; rejilla alineada
    {
        SurveyGrid g;
        g.reset();
        auto a = capture(0, 0);
        add(g, survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, 0));
        g.end_sweep();
        const auto s = g.spectrum();
        bool dc = false, edge = false;
        for (const auto &b : s) {
            dc |= std::fabs(b.mhz - 5700) < 0.2;
            edge |= b.mhz < 5690 || b.mhz > 5710;
        }
        check(!dc && !edge && !s.empty(), "sin bins junto a DC ni fuera de [-10, +10) MHz");
    }
    // pasos a 20 MHz: cada bin lo mide un solo paso (sin solapes que lo cuenten dos veces por barrido)
    {
        auto a = capture(0, 0);
        const auto s1 = survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, 0);
        const auto s2 = survey_measure(a.data(), a.size(), 5720e6, kFs, kReach, 0);
        long max1 = -1, min2 = 1 << 30;
        for (const auto &b : s1.bins) max1 = std::max(max1, b.index);
        for (const auto &b : s2.bins) min2 = std::min(min2, b.index);
        check(max1 + 1 == min2, "pasos a 20 MHz: se tocan sin solaparse");
    }
    // saturacion: muestras a fondo de escala (un VTX al lado con demasiada ganancia)
    {
        auto a = capture(0, 0);
        const auto ok = survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, 0);
        auto b = capture(0, 0);
        for (auto &v : b) v = cfs(std::clamp(v.real() * 3000.f, -2047.f, 2047.f), std::clamp(v.imag() * 3000.f, -2047.f, 2047.f));
        const auto sat = survey_measure(b.data(), b.size(), 5700e6, kFs, kReach, 0);
        std::printf("  saturacion: limpio %.4f%% (pico %.3f), saturado %.1f%%\n", ok.clip * 100, ok.peak_abs, sat.clip * 100);
        check(ok.clip == 0 && ok.peak_abs < 0.01 && sat.clip > 0.1f, "detecta muestras a fondo de escala");
        auto c = ok;
        survey_scale(c, 10);
        check(std::fabs(c.floor / ok.floor - 10) < 1e-6 && std::fabs(c.bins[5].mean / ok.bins[5].mean - 10) < 1e-6,
              "survey_scale: +10 dB = x10 en potencia");
    }
    // memoria, en segundos: dure lo que dure un barrido, una rafaga que se fue se olvida en el mismo tiempo
    {
        auto run = [&](double memoryS, double sweepS) {
            SurveyGrid g;
            g.reset();
            g.set_memory(memoryS);
            auto a = capture(0, 0);
            auto b = capture(std::sqrt(100.0), 0.3);
            double t = 0;
            g.merge(survey_measure(a.data(), a.size(), 5700e6, kFs, kReach, 0), t);
            for (; t < memoryS; t += sweepS)  // lleno de rafagas
                g.merge(survey_measure(b.data(), b.size(), 5720e6, kFs, kReach, g.reference(5720e6)), t);
            for (const double end = t + 60; t < end; t += sweepS)  // un minuto limpio
                g.merge(survey_measure(a.data(), a.size(), 5720e6, kFs, kReach, g.reference(5720e6)), t);
            const auto s = g.spectrum();
            return std::pair{level(s, 5712, 5728, &SurveyBin::mean_db), level(s, 5712, 5728, &SurveyBin::peak_db)};
        };
        const auto m15 = run(15, 3), m120 = run(120, 3), fast = run(120, 1.5);
        std::printf("  un minuto despues: 15 s -> %.1f dB, 120 s -> %.1f dB; 120 s con barridos de 1,5 s -> %.1f dB\n",
                    m15.first, m120.first, fast.first);
        check(m15.first < 2 && m120.first > 6, "Recordar: con 15 s olvida antes que con 120");
        check(std::fabs(m120.first - fast.first) < 0.5 && std::fabs(m120.second - fast.second) < 0.5,
              "Recordar: con barridos el doble de rapidos, media y pico se olvidan en el mismo tiempo");
    }
    // un VTX cercano (+50 dB) que se apaga: pasado lo que dura Recordar no queda nada de el en la media. Visto con el
    // adaptador (2026-12-27): se quedaba alta varios minutos (la media exponencial bajaba solo 4,3 dB cada memoria)
    {
        const auto left = [&](double cleanS) {
            SurveyGrid g;
            g.reset();
            g.set_memory(60);
            auto quiet = capture(0, 0);
            auto vtx = capture(std::sqrt(1e5), 1);
            double t = 0;
            g.merge(survey_measure(quiet.data(), quiet.size(), 5700e6, kFs, kReach, 0), t);
            const double ref = g.reference(5720e6);
            // el suelo del paso, el de sin VTX (en la radio, un VTX no llena el paso entero)
            const auto merge = [&](std::vector<cfs> &x) {
                auto st = survey_measure(x.data(), x.size(), 5720e6, kFs, kReach, ref);
                st.floor = ref;
                g.merge(st, t);
            };
            for (; t < 120; t += 1.5) merge(vtx);
            for (; t < 120 + cleanS; t += 1.5) merge(quiet);
            const auto s = g.spectrum();
            return std::pair{level(s, 5712, 5728, &SurveyBin::mean_db), level(s, 5712, 5728, &SurveyBin::peak_db)};
        };
        const auto [half, half_pk] = left(30);
        const auto [late, late_pk] = left(55);
        const auto [gone, gone_pk] = left(63);
        std::printf("  VTX apagado, Recordar 60 s: a los 30 s %.1f dB (pico %.1f), a los 55 s %.1f dB "
                    "(pico %.1f), a los 63 s %.1f dB (pico %.1f)\n", half, half_pk, late, late_pk, gone, gone_pk);
        check(half > 40, "VTX apagado hace 30 s de 60: aun cuenta en la media");
        check(gone < 2, "VTX apagado hace mas de 60 s: la media lo ha olvidado");
        check(half_pk >= half && late_pk >= late, "VTX apagado: el pico nunca por debajo de la media");
        check(gone_pk < 6, "VTX apagado hace mas de 60 s: el pico tambien lo ha olvidado");
    }
    // la ultima pasada (cascada): su pico. Un WiFi a rafagas (10 % del tiempo, +20 dB) llega a sus +20 dB, muy por
    // encima de su media (con beacons, ~1 %, la media ni se mueve); el VTX que se apaga deja de verse en la pasada
    // siguiente, mientras el pico de los ultimos segundos aun lo recuerda
    {
        SurveyGrid g;
        g.reset();
        auto quiet = capture(0, 0);
        auto vtx = capture(std::sqrt(100.0), 1);       // +20 dB en todo el paso
        auto wifi = capture(std::sqrt(100.0), 0.1);    // +20 dB en 1 rodaja de cada 10
        add(g, survey_measure(quiet.data(), quiet.size(), 5700e6, kFs, kReach, 0));
        const double floor = level(g.spectrum(), 5692, 5708, &SurveyBin::last_peak_db);
        add(g, survey_measure(wifi.data(), wifi.size(), 5740e6, kFs, kReach, g.reference(5740e6)));
        const auto w = g.spectrum();
        const double wpk = level(w, 5732, 5748, &SurveyBin::last_peak_db);
        const double wmean = level(w, 5732, 5748, &SurveyBin::mean_db);
        for (int i = 0; i < 5; i++) {
            add(g, survey_measure(vtx.data(), vtx.size(), 5720e6, kFs, kReach, g.reference(5720e6)));
            g.end_sweep();
        }
        const double on = level(g.spectrum(), 5712, 5728, &SurveyBin::last_peak_db);
        add(g, survey_measure(quiet.data(), quiet.size(), 5720e6, kFs, kReach, g.reference(5720e6)));
        const auto s = g.spectrum();
        const double off = level(s, 5712, 5728, &SurveyBin::last_peak_db);
        const double pk = level(s, 5712, 5728, &SurveyBin::peak_db);
        std::printf("  ultima pasada (pico): suelo %.1f dB, WiFi %.1f dB (media %.1f dB), VTX %.1f dB, apagado %.1f dB "
                    "(pico reciente %.1f dB)\n", floor, wpk, wmean, on, off, pk);
        check(floor < 6 && wpk > 18 && wpk - wmean > 6, "last_peak_db: un WiFi a rafagas, con su pico, no su media");
        check(on > 15 && off < 6 && pk > 15, "last_peak_db: la ultima pasada, sin el pico de las anteriores");
        // la linea de "ahora": la media de esa pasada. Al apagarse el VTX cae a la siguiente, con la media aun alta
        const double now = level(s, 5712, 5728, &SurveyBin::last_mean_db);
        const double mean = level(s, 5712, 5728, &SurveyBin::mean_db);
        add(g, survey_measure(vtx.data(), vtx.size(), 5720e6, kFs, kReach, g.reference(5720e6)));
        const double back = level(g.spectrum(), 5712, 5728, &SurveyBin::last_mean_db);
        std::printf("  ultima pasada (media): VTX apagado %.1f dB (media %.1f dB), encendido otra vez %.1f dB\n", now,
                    mean, back);
        check(now < 2 && mean > 15, "last_mean_db: el VTX apagado ya no esta, aunque la media lo recuerde");
        check(back > 15, "last_mean_db: el VTX encendido se ve en la primera pasada");
    }
    // floor_db: el suelo de la banda (mediana de los pasos, dB en unidades de la FFT) para ver si sube en todos los
    // canales (una emisora cerca a mucha potencia). Los pasos medidos con menos ganancia (recortaban) no cuentan:
    // su suelo, reescalado, sale mas alto que el del chip
    {
        const auto grid = [](double amp, const std::vector<std::pair<double, double>> &steps) {
            SurveyGrid g;
            g.reset();
            for (const auto &[c, scale_db] : steps) {
                const auto x = capture(amp, 1);
                SurveyStep st = survey_measure(x.data(), x.size(), c, kFs, kReach, 0);
                survey_scale(st, scale_db);
                add(g, st);
            }
            return g;
        };
        SurveyGrid empty;
        empty.reset();
        check(empty.floor_db() == 0, "floor_db: sin pasos medidos, 0 (no se sabe)");
        const double quiet = grid(0, {{5700e6, 0}, {5720e6, 0}}).floor_db();
        const double loud = grid(std::sqrt(3.0), {{5700e6, 0}, {5720e6, 0}}).floor_db();
        std::printf("  suelo: %.1f dB; con 6 dB mas de ruido, %.1f dB\n", quiet, loud);
        check(std::abs(loud - quiet - 6) < 0.7, "floor_db: sigue al ruido de toda la banda (+6 dB)");
        const SurveyGrid mixed = grid(0, {{5700e6, 0}, {5720e6, 0}, {5740e6, 20}, {5760e6, 20}});
        const std::map<long, double> gain{{5740000, 10}, {5760000, 10}, {5700000, 30}};
        check(std::abs(mixed.floor_db(gain, 30) - quiet) < 0.7 && mixed.floor_db() > quiet + 5,
              "floor_db: sin los pasos medidos con menos ganancia");
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
