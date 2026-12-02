// fpv::HdzWatch (src/radio/hdz_watch.h) sin adaptador: el video HDZero se decodifica en su propio hilo y el que le da
// las muestras nunca espera.
//   hdz_watch_test                          ruido: ni imagen ni enganche; reiniciar y cerrar sin bloquearse
//   hdz_watch_test GRABACION.cs16 OFFSET    ademas, una grabacion de un VTX HDZero a 40 MS/s (int16 I,Q = valor x 16,
//                                           como las de "Grabar IQ"), a ritmo real: imagenes de 960x720 a ~60/s
// Las grabaciones reales no estan en el repositorio (5 s son 800 MB): la CI solo hace la primera parte.
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "hdz_watch.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

constexpr size_t kBank = 8192;  // muestras por banco, como fpv::Radio

using cf = std::complex<float>;
using clk = std::chrono::steady_clock;

struct Counter {
    int frames = 0, wrong = 0;
};

// lo que ve quien recibe las imagenes (fpv::Radio las pasa tal cual a la ventana)
kp::FrameSink sink(Counter &c) {
    return [&c](const kp::Frame &f) {
        c.frames++;
        if (f.width != 960 || f.height != 720 || !f.data) c.wrong++;
    };
}

void wait_for(const fpv::HdzWatch &w, uint64_t pushed, double seconds) {
    const auto end = clk::now() + std::chrono::duration<double>(seconds);
    while (w.stats().decoded < pushed && clk::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

void noise() {
    Counter c;
    std::mt19937 rng(1);
    std::normal_distribution<float> n(0, 40);  // ruido del ADC sin senal: unas decenas de unidades
    std::vector<cf> bank(kBank);
    {
        fpv::HdzWatch w(sink(c));
        w.restart(-2e6);
        for (int i = 0; i < 2441; i++) {  // 0,5 s a 40 MS/s
            for (auto &s : bank) s = cf(std::round(n(rng)), std::round(n(rng)));
            w.push(bank.data(), bank.size());
        }
        wait_for(w, 2441, 10);
        const auto st = w.stats();
        check(st.decoded + st.queue_dropped == 2441, "ruido: cada banco se decodifica o se descarta, ninguno se pierde");
        check(c.frames == 0 && st.frames == 0 && !st.locked, "ruido: ni imagenes ni enganche");
        w.restart(1e6);  // otro canal: un decodificador nuevo
        for (int i = 0; i < 50; i++) w.push(bank.data(), bank.size());
    }  // se destruye con bancos en la cola: no debe bloquearse
    check(true, "reiniciar y cerrar con bancos en la cola: sin bloquearse");
}

void recording(const char *path, double offset) {
    FILE *f = std::fopen(path, "rb");
    if (!f) {
        check(false, std::string("abrir ") + path);
        return;
    }
    Counter c;
    fpv::HdzWatch w(sink(c));
    w.restart(offset);
    std::vector<int16_t> raw(2 * kBank);
    std::vector<cf> bank(kBank);
    uint64_t banks = 0;
    const auto t0 = clk::now();
    while (std::fread(raw.data(), 4, kBank, f) == kBank) {
        for (size_t i = 0; i < kBank; i++) bank[i] = cf(raw[2 * i] / 16.0f, raw[2 * i + 1] / 16.0f);
        w.push(bank.data(), bank.size());
        // a ritmo real, como el adaptador: 8192 muestras son 0,2 ms a 40 MS/s
        std::this_thread::sleep_until(t0 + std::chrono::duration<double>(++banks * kBank / 40e6));
    }
    std::fclose(f);
    wait_for(w, banks, 10);
    const auto st = w.stats();
    const double seconds = banks * kBank / 40e6;
    std::printf("  %.2f s: %llu imagenes, %llu descartadas, cola %llu, EVM %.1f dB, %s\n", seconds,
                static_cast<unsigned long long>(st.frames), static_cast<unsigned long long>(st.dropped),
                static_cast<unsigned long long>(st.queue_dropped), st.evm_db, st.locked ? "enganchado" : "sin enganche");
    check(c.frames > 0.9 * 60 * (seconds - 0.2), "grabacion: ~60 imagenes por segundo");
    check(c.wrong == 0, "grabacion: todas de 960x720");
    check(st.frames == static_cast<uint64_t>(c.frames), "grabacion: las imagenes que cuenta son las que entrega");
    check(st.queue_dropped == 0, "grabacion a ritmo real: ningun banco descartado");
}
}  // namespace

int main(int argc, char **argv) {
    noise();
    if (argc >= 3) recording(argv[1], std::atof(argv[2]));
    else std::printf("(sin grabacion real: solo ruido)\n");
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
