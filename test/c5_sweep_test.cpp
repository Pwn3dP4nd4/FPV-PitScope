// Barrido de espectro del ESP32-C5 (src/c5_sweep.cpp): la lectura del puerto con tramas sinteticas y con una
// captura real (test/data/c5_sweep_r1.raw: 5 barridos 5640..5960 MHz, ganancia 60, un VTX analogico en R1).
//   c5_sweep_test        todos los casos; sale con 1 si alguno falla
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "c5_sweep.h"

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
            const bool nearR1 = std::fabs(b.mhz - 5658) < 12, spur = std::fabs(b.mhz - 5762.5) < 2;
            if (!nearR1 && !spur) rest.push_back(b.db);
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
}  // namespace

int main() {
    protocol();
    stitching();
    realCapture();
    std::printf("%s\n", failures ? "HAY FALLOS" : "todo ok");
    return failures ? 1 : 0;
}
