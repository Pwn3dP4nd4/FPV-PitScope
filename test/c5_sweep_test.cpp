// Barrido de espectro del ESP32-C5 (src/c5_sweep.cpp): la lectura del puerto con tramas sinteticas y con una
// captura real (test/data/c5_sweep_r1.raw: 5 barridos 5640..5960 MHz, ganancia 60, un VTX analogico en R1; y
// c5_sweep_r1_near.raw: 5 barridos 5633..5933, el VTX mas cerca, a 54 dB; c5_sweep_r1_fm.raw: 12 barridos
// 5633..5933, R1 a ~50 dB con imagen, cuya portadora se mueve de 5655,5 a 5659,6 MHz de un barrido a otro).
//   c5_sweep_test        todos los casos; sale con 1 si alguno falla
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "c5_sweep.h"
#include "elrs_advisor.h"

using namespace c5;

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// un paso como lo manda el C5: nfft valores en dB
std::string frame(int mhz, const std::vector<float> &db, bool goodCrc = true) {
    std::string payload;
    for (float d : db) {
        const auto v = static_cast<int16_t>(std::lround(d * 100));
        payload += static_cast<char>(v & 0xff);
        payload += static_cast<char>((v >> 8) & 0xff);
    }
    uint32_t crc = crc32(reinterpret_cast<const uint8_t *>(payload.data()), payload.size());
    if (!goodCrc) crc ^= 1;
    char h[96];
    std::snprintf(h, sizeof h, "SWP %d %zu %08x 4321\n", mhz, db.size(), crc);
    return h + payload;
}
std::vector<float> flat(float db) { return std::vector<float>(kNfft, db); }

std::vector<Sweep> feedAll(SweepReader &r, const std::string &s) { return r.feed(s.data(), s.size()); }

void protocol() {
    const std::string nine = "123456789";
    check(crc32(reinterpret_cast<const uint8_t *>(nine.data()), nine.size()) == 0xCBF43926u, "crc32 como zlib");
    check(sweepCommand(5640, 5960) == "SWEEP 5640 5960 20 0 256 8", "la orden SWEEP");

    SweepReader r;
    std::vector<float> ramp(kNfft);
    for (int k = 0; k < kNfft; ++k) ramp[k] = -30 + k * 0.25f;
    const std::string a = frame(5640, ramp) + frame(5660, flat(-21.5f));
    check(feedAll(r, a).empty(), "sin END SWEEP, el barrido no ha acabado");
    const auto s = feedAll(r, "END SWEEP 2 9400\n");
    check(s.size() == 1 && s[0].steps.size() == 2 && s[0].badSteps == 0, "dos pasos y el final: un barrido");
    check(!s.empty() && s[0].steps[0].centreMhz == 5640 && std::fabs(s[0].steps[0].db[10] - (-27.5f)) < 0.01f &&
              std::fabs(s[0].steps[1].db[200] - (-21.5f)) < 0.01f,
          "los dB de cada punto, en su paso");

    SweepReader slow;
    std::vector<Sweep> got;
    const std::string all = a + "END SWEEP 2 9400\n";
    for (char c : all)
        for (auto &x : slow.feed(&c, 1)) got.push_back(x);
    check(got.size() == 1 && got[0].steps.size() == 2 && got[0].steps[0].db == s[0].steps[0].db,
          "byte a byte, lo mismo");

    SweepReader bad;
    const auto b =
        feedAll(bad, frame(5640, flat(-20), false) + frame(5660, flat(-19)) + "END SWEEP 2 9400\n");
    check(b.size() == 1 && b[0].badSteps == 1 && b[0].steps.size() == 1 && b[0].steps[0].centreMhz == 5660,
          "un paso con el CRC mal se descarta y se cuenta");

    SweepReader junk;
    const auto j = feedAll(junk, "SWP 5640 99999 00000000 1\nOK\n" + frame(5660, flat(-19)) + "END SWEEP 1 1\n");
    check(j.size() == 1 && j[0].steps.size() == 1 && j[0].badSteps == 1, "una cabecera imposible no se lee");

    // una frecuencia que no puede ser (el fuzzing: -9,2e18 MHz desbordaba la cuenta de SurveyGrid) se descarta y se
    // cuenta, como un CRC mal
    for (const char *mhz : {"-9223372036854775808", "0", "1e30", "nan", "inf"}) {
        SweepReader far;
        std::string f = frame(5640, flat(-20));
        f.replace(4, 4, mhz);  // "SWP 5640 ..." -> "SWP <mhz> ..."
        const auto x = feedAll(far, f + frame(5660, flat(-19)) + "END SWEEP 2 9400\n");
        check(x.size() == 1 && x[0].steps.size() == 1 && x[0].badSteps == 1 && x[0].steps[0].centreMhz == 5660,
              (std::string("una frecuencia imposible (") + mhz + " MHz) se descarta y se cuenta").c_str());
    }

    SweepReader tail;  // lo ultimo del video (sin \n) pegado delante del primer paso del barrido siguiente
    const auto t = feedAll(tail, std::string("\xd5\x11\x01video") + frame(5660, flat(-19)) + "END SWEEP 1 1\n");
    check(t.size() == 1 && t[0].steps.size() == 1, "lo que queda de otra cosa delante de una cabecera no la tapa");

    check(findReply("CAPS SPEC SWEEP FWOPT DDC\n", "CAPS") == "CAPS SPEC SWEEP FWOPT DDC", "una respuesta entera");
    check(findReply("CAPS SPEC FREQK FWOPT", "CAPS").empty(), "a medias (sin \\n), aun no");
    check(findReply("OK\r\nFWOPT DDC SPECDB\nFWOPT 0.7.1 C5\n", "FWOPT") == "FWOPT DDC SPECDB",
          "la primera linea que empieza por la palabra");
    check(findReply("CAPS FREQK FWOPT DDC\nFWOPT 0.7.1-dev espsoup\r\n", "FWOPT") == "FWOPT 0.7.1-dev espsoup",
          "la palabra en medio de otra linea no cuenta");
    check(findReply("FWOPTX 1\nC5SDR 6 burst 16380\n", "C5SDR") == "C5SDR 6 burst 16380", "otra palabra, no");

    SweepReader err;
    check(feedAll(err, "ERR busy\n").empty() && err.error() == "busy", "ERR: el motivo, sin barrido");
}

void stitching() {
    Sweep s;
    for (int c : {5640, 5660, 5680}) s.steps.push_back(Step{double(c), flat(-21)});
    for (int k = 0; k < kNfft; ++k) s.steps[1].db[k] += k == 128 + 16 ? 30.f : 0.f;  // 5660 + 5 MHz
    const auto bins = stitch(s);
    check(bins.size() == 3 * 64, "de cada paso, 20 MHz (64 puntos)");
    bool even = true;
    for (size_t i = 1; i < bins.size(); ++i) even = even && std::fabs(bins[i].mhz - bins[i - 1].mhz - 0.3125) < 1e-9;
    check(!bins.empty() && bins.front().mhz == 5630 && even, "seguidos, sin huecos ni repetidos, desde 5630");
    const auto top = std::max_element(bins.begin(), bins.end(), [](auto &a, auto &b) { return a.db < b.db; });
    check(top->mhz == 5665 && std::fabs(top->db - 30) < 0.01f, "una senal: su MHz y sus dB sobre el suelo");
    check(std::count_if(bins.begin(), bins.end(), [](auto &b) { return b.db != 0; }) == 1, "el resto, en 0 dB");
}

void realCapture() {
    std::ifstream f(KP_TEST_DATA "/c5_sweep_r1.raw", std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(f)), {});
    SweepReader r;
    const auto sweeps = feedAll(r, raw);
    check(sweeps.size() == 5, "captura real: 5 barridos");
    bool all = true, r1 = true, quiet = true, floor0 = true;
    for (const auto &s : sweeps) {
        all = all && s.steps.size() == 17 && s.badSteps == 0;
        const auto bins = stitch(s);
        std::vector<float> rest;
        float best = -99;
        double bestMhz = 0;
        for (const auto &b : bins) {
            if (b.db > best) best = b.db, bestMhz = b.mhz;
            // fuera de R1 y de una portadora estrecha que habia en 5762,5 (RF de verdad, no del C5: src/c5_sweep.h)
            const bool nearR1 = std::fabs(b.mhz - 5658) < 12, carrier = std::fabs(b.mhz - 5762.5) < 2;
            if (!nearR1 && !carrier) rest.push_back(b.db);
        }
        r1 = r1 && best > 40 && std::fabs(bestMhz - 5658.5) <= 1.5;
        std::sort(rest.begin(), rest.end());
        quiet = quiet && rest[rest.size() * 95 / 100] < 4;
        floor0 = floor0 && std::fabs(rest[rest.size() / 2]) < 0.5f;
    }
    check(all, "captura real: 17 pasos cada uno, ninguno mal");
    check(r1, "captura real: R1 en 5658 +-1,5 MHz, a mas de 40 dB");
    check(floor0, "captura real: fuera de R1, mediana en 0 dB");
    check(quiet, "captura real: fuera de R1, p95 por debajo de 4 dB");
}

// lo que vera el analizador: los barridos del C5 acumulados por fpv::SurveyGrid, como los del RTL8812BU
void survey() {
    Sweep s;
    for (int c : {5640, 5660, 5680}) s.steps.push_back(Step{double(c), flat(-21)});
    for (int k = 0; k < kNfft; ++k) s.steps[1].db[k] += k == 128 + 16 ? 30.f : 0.f;  // 5665 MHz
    const auto steps = surveySteps(s, fpv::SurveyGrid::kLo);
    check(steps.size() == 3 && steps[0].bins.size() == 128 && steps[0].centre_hz == 5640e6,
          "un paso por paso, cada punto en dos casillas de 156,25 kHz");
    fpv::SurveyGrid g;
    g.reset();
    for (const auto &st : steps) g.merge(st, 0);
    g.end_sweep();
    const auto bins = g.spectrum();
    const auto top = std::max_element(bins.begin(), bins.end(), [](auto &a, auto &b) { return a.mean_db < b.mean_db; });
    check(bins.size() == 3 * 128 && std::fabs(bins.front().mhz - 5629.921875) < 1e-6,
          "de 5630 a 5690 MHz (el primer punto cubre desde 5629,84)");
    check(std::fabs(top->mhz - 5665) < 0.2 && std::fabs(top->mean_db - 30) < 0.01f && top->duty == 1,
          "la senal: su MHz, sus dB y duty 1");
    check(std::count_if(bins.begin(), bins.end(), [](auto &b) { return b.duty > 0 || std::fabs(b.mean_db) > 0.01f; })
              == 2,
          "el resto, en 0 dB y duty 0");

    std::ifstream f(KP_TEST_DATA "/c5_sweep_r1.raw", std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(f)), {});
    SweepReader r;
    fpv::SurveyGrid real;
    real.reset();
    for (const auto &sw : feedAll(r, raw)) {
        for (const auto &st : surveySteps(sw, fpv::SurveyGrid::kLo)) real.merge(st, 0);
        real.end_sweep();
    }
    const auto rb = real.spectrum();
    float r1 = -99, rest = -99;
    for (const auto &b : rb) {
        if (std::fabs(b.mhz - 5658) < 3) r1 = std::max(r1, b.mean_db);
        else if (std::fabs(b.mhz - 5658) > 12 && std::fabs(b.mhz - 5762.5) > 2) rest = std::max(rest, b.mean_db);
    }
    check(real.sweeps() == 5 && r1 > 35 && rest < 6,
          "captura real en el analizador: R1 a mas de 35 dB, el resto bajo 6");
}

// varios barridos del C5 por cada uno del analizador (Survey)
Sweep threeSteps(float toneDb) {
    Sweep s;
    for (int c : {5640, 5660, 5680}) s.steps.push_back(Step{double(c), flat(-21)});
    s.steps[1].db[128 + 16] += toneDb;  // 5665 MHz
    return s;
}
const fpv::SurveyBin *at(const std::vector<fpv::SurveyBin> &bins, double mhz) {
    for (const auto &b : bins)
        if (std::fabs(b.mhz - mhz) < 0.08) return &b;
    return nullptr;
}

// los barridos del C5, uno cada 88,6 ms (16 pasos, medido)
constexpr double kC5SweepS = 0.0886;
void add(Survey &s, const Sweep &sweep) {
    static double t = 0;
    s.add(sweep, t += kC5SweepS);
}

void survey58() {
    const int k58 = sweepsPerSurvey(5633, 5933), k24 = sweepsPerSurvey(2412, 2472);
    check(std::fabs(k58 * 16 * 5.55 - 3000) < 150, "5,8 GHz: un barrido del analizador dura ~3 s, como el del RTL");
    check(std::fabs(k24 * 4 * 5.55 - 500) < 30, "2,4 GHz: ~0,5 s, como el del RTL");

    Survey s;
    s.reset(fpv::SurveyGrid::kLo, 0, 3);
    for (int i = 0; i < 5; ++i) add(s, threeSteps(0));
    check(s.sweeps() == 1, "3 barridos del C5 por cada uno del analizador: 5 son 1");
    add(s, threeSteps(0));
    check(s.sweeps() == 2, "y 6 son 2");

    // un VTX que se enciende en uno de cada tres barridos del C5: duty 1/3; la cascada ve su pico todo el barrido
    Survey t;
    t.reset(fpv::SurveyGrid::kLo, 0, 3);
    t.setMemory(12 * kC5SweepS);
    for (int i = 0; i < 12; ++i) add(t, threeSteps(i % 3 == 0 ? 30.f : 0.f));
    const auto tBins = t.spectrum();  // at() apunta dentro: que siga vivo
    const auto *b = at(tBins, 5665.078125);
    check(b && std::fabs(b->duty - 1.f / 3) < 0.02f, "rafagas: duty de todas las medidas (1 de cada 3)");
    check(b && b->last_peak_db > 29, "la cascada: el pico de todo el barrido, aunque el ultimo del C5 no lo vea");
    check(b && b->mean_db > 20 && b->mean_db < 26, "la media, de todas las medidas (~25 dB)");

    // la memoria va en segundos, no en barridos del C5
    Survey m;
    m.reset(fpv::SurveyGrid::kLo, 0, 3);
    m.setMemory(12 * kC5SweepS);
    for (int i = 0; i < 12; ++i) add(m, threeSteps(30));
    for (int i = 0; i < 6; ++i) add(m, threeSteps(0));
    const auto mBins = m.spectrum();  // at() apunta dentro: que siga vivo
    const auto *c = at(mBins, 5665.078125);
    check(c && c->mean_db > 20, "media memoria sin senal: aun cuenta");
    for (int i = 0; i < 8; ++i) add(m, threeSteps(0));
    const auto goneBins = m.spectrum();
    const auto *gone = at(goneBins, 5665.078125);
    check(gone && gone->mean_db < 3, "mas que la memoria sin senal: olvidada");

    // la captura real, con 5 barridos del C5 por cada uno del analizador
    std::ifstream f(KP_TEST_DATA "/c5_sweep_r1.raw", std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(f)), {});
    SweepReader r;
    Survey real;
    real.reset(fpv::SurveyGrid::kLo, 0, 5);
    for (const auto &sw : feedAll(r, raw)) add(real, sw);
    const auto realBins = real.spectrum();  // at() apunta dentro: que siga vivo
    const auto *r1 = at(realBins, 5658.828125);
    check(real.sweeps() == 1 && r1 && r1->mean_db > 30 && r1->duty == 1,
          "captura real: R1 en un barrido del analizador");
}

// el espectro de c5::Survey: suelo en 0 dB, cada 156,25 kHz
std::vector<fpv::SurveyBin> floorBins() {
    std::vector<fpv::SurveyBin> v;
    for (double f = 5630.078125; f < 5950; f += 0.15625) v.push_back(fpv::SurveyBin{f, 0.5f, 0, 2, 0, 0});
    return v;
}
void block(std::vector<fpv::SurveyBin> &v, double lo, double hi, float mean, float duty) {
    for (auto &b : v)
        if (b.mhz >= lo && b.mhz <= hi) b.mean_db = mean, b.duty = duty;
}

void vtx() {
    auto v = floorBins();
    check(findVtx(v).empty(), "VTX: solo suelo, ninguno");
    block(v, 5653, 5663, 35, 1);
    block(v, 5657, 5657.5, 8, 1);  // un bache dentro del canal (la forma del FM)
    auto f = findVtx(v);
    check(f.size() == 1 && std::fabs(f[0].mhz - 5658) < 0.5 && f[0].name == "R1" && f[0].snrDb == 35 &&
              std::fabs(f[0].bwMhz - 10) < 0.5,
          "VTX: un bloque de 10 MHz siempre encendido es un VTX (R1), con un bache dentro");

    auto o = floorBins();
    block(o, 5762.3, 5762.6, 11, 1);   // una portadora estrecha: un punto
    block(o, 5735, 5755, 12, 0.3f);    // WiFi: 20 MHz, a rafagas
    block(o, 5780, 5788, 15, 0.2f);    // a rafagas aunque sea estrecho
    block(o, 5830, 5857, 20, 1);       // HDZero: 27 MHz
    block(o, 5900, 5908, 8, 1);        // demasiado flojo
    check(findVtx(o).empty(), "VTX: ni portadora estrecha, ni WiFi, ni rafagas, ni HDZero, ni algo flojo");

    auto sb = floorBins();
    block(sb, 5653, 5663, 50, 1);
    block(sb, 5642, 5650, 30, 0.7f);  // sus bandas laterales: fuertes pero no siempre encendidas
    const auto fs = findVtx(sb);
    check(fs.size() == 1 && fs[0].name == "R1", "VTX: las bandas laterales de uno fuerte no son otro VTX");

    auto two = floorBins();
    block(two, 5653, 5663, 45, 1);   // R1
    block(two, 5801, 5811, 30, 1);   // R5, 150 MHz mas alla y 15 dB mas flojo
    const auto ft = findVtx(two);
    check(ft.size() == 2 && ft[0].name == "R1" && ft[1].name == "R5", "VTX: dos lejos el uno del otro, los dos");

    SweepReader rn;
    Survey near;
    near.reset(fpv::SurveyGrid::kLo, 0, 5);
    std::ifstream fn(KP_TEST_DATA "/c5_sweep_r1_near.raw", std::ios::binary);
    const std::string rawNear((std::istreambuf_iterator<char>(fn)), {});
    for (const auto &sw : feedAll(rn, rawNear)) add(near, sw);
    const auto nv = findVtx(near.spectrum());
    check(nv.size() == 1 && nv[0].name == "R1" && nv[0].snrDb > 50,
          "captura real con R1 a 54 dB: solo R1, sus bandas laterales no");

    // como en la app: tras cada barrido del C5, con los de un barrido del analizador (sweepsPerSurvey)
    SweepReader rf;
    Survey fm;
    fm.reset(fpv::SurveyGrid::kLo, 0, sweepsPerSurvey(5633, 5942));
    std::ifstream ff(KP_TEST_DATA "/c5_sweep_r1_fm.raw", std::ios::binary);
    const std::string rawFm((std::istreambuf_iterator<char>(ff)), {});
    int fmOk = 0, fmSweeps = 0;
    for (const auto &sw : feedAll(rf, rawFm)) {
        add(fm, sw);
        ++fmSweeps;
        const auto fv = fm.vtx();
        fmOk += fv.size() == 1 && fv[0].name == "R1" && fv[0].snrDb > 45;
    }
    check(fmSweeps == 12 && fmOk == fmSweeps, "captura real, la portadora de R1 se mueve: R1 en todos los barridos (" +
                                                  std::to_string(fmOk) + " de " + std::to_string(fmSweeps) + ")");

    std::ifstream fi(KP_TEST_DATA "/c5_sweep_r1.raw", std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(fi)), {});
    SweepReader r;
    Survey real;
    real.reset(fpv::SurveyGrid::kLo, 0, 5);
    for (const auto &sw : feedAll(r, raw)) add(real, sw);
    const auto rv = findVtx(real.spectrum());
    check(rv.size() == 1 && rv[0].name == "R1" && std::fabs(rv[0].mhz - 5658) < 1.5 && rv[0].snrDb > 35 &&
              rv[0].bwMhz >= kVtxMinBw && rv[0].bwMhz <= kVtxMaxBw,
          "captura real: un VTX, R1");
}

// un barrido del C5 con un VTX de 6 MHz en R6, o sin el
Sweep sweepWithR6(bool on) {
    Sweep sw;
    for (int f = 5633; f <= 5942; f += int(kStepMhz)) {
        Step st{double(f), std::vector<float>(kNfft, 0.f)};
        for (int k = 0; on && k < kNfft; ++k)
            if (std::fabs(f + (k - kNfft / 2) * kFsMhz / kNfft - 5843) < 3) st.db[k] = 35;
        sw.steps.push_back(std::move(st));
    }
    return sw;
}

// Un VTX que se enciende o se apaga con el analisis en marcha, con la memoria del analizador a 15 s. Medido con la
// placa: R6 tardaba ~13 s en reconocerse y mientras tanto parecia la red WiFi 169
void vtxTurnsOn() {
    constexpr double kSweepS = 0.09, kOnS = 30, kOffS = 60;
    Survey s;
    s.reset(fpv::SurveyGrid::kLo, 0, sweepsPerSurvey(5633, 5942));
    s.setMemory(15);
    double seen = -1, gone = -1;
    bool early = false, steady = true;
    for (double t = 0; t < kOffS + 20; t += kSweepS) {
        s.add(sweepWithR6(t >= kOnS && t < kOffS), t);
        const auto v = s.vtx();
        const bool r6 = v.size() == 1 && v[0].name == "R6";
        if (t < kOnS) early = early || !v.empty();
        else if (t < kOffS && seen < 0) seen = r6 ? t - kOnS : -1;
        else if (t < kOffS) steady = steady && r6;
        else if (gone < 0 && v.empty()) gone = t - kOffS;
    }
    check(!early, "VTX apagado: ninguno");
    check(seen >= 0 && seen <= 3, "VTX que se enciende: reconocido en 3 s (" + std::to_string(seen) + ")");
    check(steady, "VTX encendido a mitad del analisis: uno solo, y sigue ahi");
    check(gone >= 0 && gone <= 3, "VTX que se apaga: deja de estar en 3 s (" + std::to_string(gone) + ")");
}

// mhz,mean_db,peak_db,duty (radio_live --survey 2402 2482 --dump)
std::vector<elrs::Bin> loadCsv(const std::string &path) {
    std::ifstream f(path);
    std::string line;
    std::getline(f, line);
    std::vector<elrs::Bin> out;
    elrs::Bin b;
    char c;
    while (f >> b.mhz >> c >> b.mean_db >> c >> b.peak_db >> c >> b.duty) out.push_back(b);
    return out;
}

// el espectro de 2,4 GHz de c5::Survey como lo ve el analizador ELRS (src/elrs_analyzer.cpp, toBins)
std::vector<elrs::Bin> c5Elrs(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(f)), {});
    const double lo = 2402, hi = 2482;
    SweepReader r;
    Survey s;
    s.setMemory(2.5);
    s.reset(lo * 1e6, int(std::ceil((hi - lo) * 1e6 / fpv::SurveyGrid::kBin)), sweepsPerSurvey(2412, 2472));
    for (const auto &sw : feedAll(r, raw)) add(s, sw);
    std::vector<elrs::Bin> out;
    for (const auto &b : s.spectrum()) out.push_back({b.mhz, b.mean_db, b.peak_db, b.duty});
    return out;
}

void elrs24() {
    check(dutyLikeRtl(0) == 0 && dutyLikeRtl(kC5NoiseDuty) == kC5NoiseDuty && dutyLikeRtl(0.005f) == 0.005f,
          "duty a 2,4 GHz: el ruido del C5 se queda como esta");
    check(std::fabs(dutyLikeRtl(0.05f) - (kC5NoiseDuty + kDutyToRtl * (0.05f - kC5NoiseDuty))) < 1e-6f &&
              dutyLikeRtl(0.9f) == 1,
          "duty a 2,4 GHz: lo que pasa del ruido, por kDutyToRtl (hasta 1)");

    // medidas de verdad, el RTL8812BU y el C5 a la vez (60 s, 2026-12-09; del C5, los ultimos 115 barridos: la memoria
    // del analizador): sin ELRS con mucha WiFi, y la emisora ELRS a 100 mW a 1,5 m a 250 Hz y a 500 Hz enlazada
    using elrs::Verdict;
    struct Pair {
        const char *c5, *rtl;
        Verdict rtlVerdict;
    };
    for (const Pair &p : {Pair{"c5_elrs_24_off_wifi.raw", "elrs_24_off_wifi_with_c5.csv", Verdict::Heavy},
                          Pair{"c5_elrs_24_on_250hz_near.raw", "elrs_24_on_250hz_near.csv", Verdict::Heavy},
                          Pair{"c5_elrs_24_on_500hz_link.raw", "elrs_24_on_500hz_link.csv", Verdict::Heavy}}) {
        const auto c = elrs::analyse(c5Elrs(std::string(KP_TEST_DATA) + "/" + p.c5), elrs::Use::Racing,
                                     elrs::Region::Fcc);
        const auto r = elrs::analyse(loadCsv(std::string(KP_TEST_DATA) + "/" + p.rtl), elrs::Use::Racing,
                                     elrs::Region::Fcc);
        int same = 0;
        for (size_t i = 0; i < c.channels.size() && i < r.channels.size(); ++i)
            same += c.channels[i].measured && r.channels[i].measured && c.channels[i].level == r.channels[i].level;
        check(r.verdict == p.rtlVerdict && c.verdict != Verdict::Clean,
              std::string("2,4 GHz real: el C5 no ve limpio lo que el RTL ve ocupado (") + p.c5 + ")");
        // sin pasar el duty a la escala del RTL: 27-41 de 78; con: 40-59. El RTL consigo mismo, un minuto despues en la
        // misma escena: 52 con WiFi, 60-66 con el ELRS (con WiFi el C5 aun se queda corto)
        check(same >= 40, std::string("2,4 GHz real: el C5 ve como el RTL al menos 40 de 78 canales (") + p.c5 +
                              ": " + std::to_string(same) + ")");
    }
}
}  // namespace

int main() {
    protocol();
    stitching();
    realCapture();
    survey();
    survey58();
    vtx();
    vtxTurnsOn();
    elrs24();
    std::printf("%s\n", failures ? "HAY FALLOS" : "todo ok");
    return failures ? 1 : 0;
}
