// fpv::HdzWatch (src/radio/hdz_watch.h) sin adaptador: el video HDZero se decodifica en su propio hilo y el que le da
// las muestras nunca espera.
//   hdz_watch_test                          ruido: ni imagen ni enganche; reiniciar y cerrar sin bloquearse; y un
//                                           transmisor sintetico (hdz_tx.h de fpvDROID) en cada modo de video, con OSD,
//                                           con bancos perdidos y en un modo que no se decodifica
//   hdz_watch_test --write F.cs16 OFFSET    graba medio segundo de ese transmisor, para radio_sim
//   hdz_watch_test GRABACION.cs16 OFFSET    ademas, una grabacion de un VTX HDZero a 40 MS/s (int16 I,Q = valor x 16,
//                                           como las de "Grabar IQ"), a ritmo real: imagenes de 960x720 a ~60/s;
//                                           y la misma con su centro en la DC del receptor (canales R2 y R7)
// Las grabaciones reales no estan en el repositorio (5 s son 800 MB): la CI solo hace lo demas.
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "hdz_tx.h"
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
    int width = 960, height = 720;  // las que se esperan
    int frames = 0, wrong = 0;
    int osd = 0;                    // imagenes con el caracter del OSD (blanco puro) en su sitio
};

const kp::OsdPainter kNoOsd;  // sin fuente: no dibuja nada

// lo que ve quien recibe las imagenes (fpv::Radio las pasa tal cual a la ventana)
kp::FrameSink sink(Counter &c) {
    return [&c](const kp::Frame &f) {
        c.frames++;
        if (f.width != c.width || f.height != c.height || !f.data) c.wrong++;
        // la primera casilla del OSD (osd_draw.h: rejilla en (20, 40) de 1280x720, caracteres de 24x36), su centro
        const int x = 32 * f.width / 1280, y = 58 * f.height / 720;
        const uint8_t *p = f.data + (size_t(y) * f.width + x) * 4;
        c.osd += p[0] == 255 && p[1] == 0 && p[2] == 255;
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
        fpv::HdzWatch w(sink(c), kNoOsd);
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

// Un segundo de video sintetico. lose: de cada tantos bancos se pierde uno (0: ninguno); told: se dice que falta
struct Run {
    const hdz::Mode *mode = &hdz::k720p60;
    int status = 0, osd_char = 0;
    int lose = 0;
    bool told = true;
    const kp::OsdPainter *osd = &kNoOsd;
};
fpv::HdzWatch::Stats transmit(const Run &r, Counter &c, double seconds = 1) {
    kp::hdztx::Options o;
    o.mode = r.mode;
    o.status = r.status ? r.status : kp::hdztx::vtx_byte(*r.mode);
    o.osd_char = r.osd_char;
    o.offset_hz = -2e6;
    kp::hdztx::Transmitter tx(o);
    c.width = r.mode->w;
    c.height = r.mode->h;
    fpv::HdzWatch w(sink(c), *r.osd);
    w.restart(o.offset_hz);
    std::vector<int16_t> raw(2 * kBank);
    std::vector<cf> bank(kBank);
    uint64_t pushed = 0, missing = 0;
    for (int b = 0; b < int(seconds * 40e6 / kBank); b++) {
        tx.next(raw.data(), nullptr, kBank);
        if (r.lose && b % r.lose == r.lose - 1) {
            missing++;
            continue;
        }
        for (size_t i = 0; i < kBank; i++) bank[i] = cf(raw[2 * i] / 16.0f, raw[2 * i + 1] / 16.0f);
        w.push(bank.data(), kBank, r.told ? missing : 0);
        missing = 0;
        if (++pushed > 400) wait_for(w, pushed - 400, 30);  // la cola no se llena, aunque el PC sea lento
    }
    wait_for(w, pushed, 30);
    return w.stats();
}

void modes() {
    for (const hdz::Mode *m : {&hdz::k720p60, &hdz::k540p90, &hdz::k540p60,
                               &hdz::k1080p30}) {
        Counter c;
        const auto st = transmit({.mode = m}, c, 1.5);
        const std::string what = std::string("modo ") + m->name + ": ";
        std::printf("  %s%d imagenes, modo '%s' a %.1f, EVM %.1f\n", what.c_str(), c.frames, st.mode, st.rate, st.evm_db);
        // el estrecho (540p60) tarda medio segundo en encontrarse; antes del estado, un modo se puede tomar por otro
        check(c.frames > 0.55 * m->fps() * 1.5, what + "llegan sus imagenes");
        check(c.wrong <= 0.1 * c.frames, what + "de su tamano");
        check(std::string(st.mode) == m->name && std::fabs(st.rate - m->fps()) < 0.1 && !st.unsupported,
              what + "dice cual es");
    }
    Counter c;
    const auto st = transmit({.status = 0x66}, c);  // 720p50
    check(st.unsupported && std::string(st.mode) == "720p50", "modo que no se decodifica: lo dice");
    check(c.frames < 20, "modo que no se decodifica: sin imagenes en cuanto se sabe");
}

void osd() {
    // una fuente con todos los caracteres de un color que el video no tiene
    kp::OsdPainter font;
    const int w = kp::OsdPainter::kGlyphW * 16, h = kp::OsdPainter::kGlyphH * 32;
    check(font.set_font(std::vector<uint32_t>(size_t(w) * h, 0xffff00ff).data(), w, h), "OSD: la fuente vale");
    Counter with, none, without;
    transmit({.osd_char = 65, .osd = &font}, with);
    transmit({.osd = &font}, none);
    transmit({.osd_char = 65}, without);
    std::printf("  OSD: %d de %d imagenes con el caracter\n", with.osd, with.frames);
    check(with.osd > 0.7 * with.frames && with.frames > 40, "OSD: el caracter, en su sitio");
    check(none.osd == 0, "OSD: sin caracteres, nada");
    check(without.osd == 0 && without.frames > 40, "OSD: sin fuente, nada");
}

void lost_banks() {
    Counter all, told, untold;
    transmit({}, all, 2);
    const auto st = transmit({.lose = 97}, told, 2);
    transmit({.lose = 97, .told = false}, untold, 2);
    std::printf("  un banco perdido de cada 97: %d imagenes diciendolo, %d sin decirlo, %d sin perdidas\n", told.frames,
                untold.frames, all.frames);
    check(st.lost == uint64_t(2 * 40e6 / kBank) / 97, "bancos perdidos: los cuenta");
    check(told.frames >= all.frames - 3, "bancos perdidos: el video sigue");
    check(told.frames > untold.frames + 20, "bancos perdidos: sin decirlo se pierden imagenes");
}

// on_grid: el mismo VTX como si estuviera en un canal de la rejilla de 5 MHz del chip (R2 5695, R7 5880): su centro en
// 0 Hz, donde cae la DC del receptor. La grabacion se desplaza -offset y se le suma una DC en la proporcion medida en
// R2 (2026-12-03, antena A del 8812BU, ganancia 30 dB: DC 10,4 frente a 229 de rms; la DC no depende de la ganancia).
// Asi, sin quitarla, el decodificador no daba ninguna imagen en R2 (EVM -7 dB). Con esta proporcion, sobre la grabacion
// de R1 (rms 315), salen 163 imagenes en 5 s; con DC 20, ninguna.
constexpr double kDcOverRms = 10.4 / 229;

// rms de las muestras (unidades del ADC) en el primer medio segundo; deja el fichero al principio
double rms_of(FILE *f) {
    std::vector<int16_t> raw(2 * kBank);
    double p = 0;
    size_t n = 0;
    for (int b = 0; b < 2441 && std::fread(raw.data(), 4, kBank, f) == kBank; b++)
        for (int16_t v : raw) p += (v / 16.0) * (v / 16.0), n++;
    std::rewind(f);
    return n ? std::sqrt(2 * p / n) : 0;
}

void recording(const char *path, double offset, bool on_grid) {
    FILE *f = std::fopen(path, "rb");
    if (!f) {
        check(false, std::string("abrir ") + path);
        return;
    }
    const std::string what = on_grid ? "en la rejilla (DC en el centro): " : "grabacion: ";
    const float dc = float(kDcOverRms * rms_of(f));
    Counter c;
    fpv::HdzWatch w(sink(c), kNoOsd);
    w.restart(on_grid ? 0 : offset);
    std::vector<int16_t> raw(2 * kBank);
    std::vector<cf> bank(kBank);
    uint64_t banks = 0;
    const auto t0 = clk::now();
    double phase = 0;  // vueltas del desplazamiento
    while (std::fread(raw.data(), 4, kBank, f) == kBank) {
        for (size_t i = 0; i < kBank; i++) bank[i] = cf(raw[2 * i] / 16.0f, raw[2 * i + 1] / 16.0f);
        if (on_grid)
            for (auto &s : bank) {
                s = s * std::polar(1.0f, float(-2 * M_PI * phase)) + cf(dc, 0);
                phase = std::fmod(phase + offset / 40e6, 1.0);
            }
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
    check(c.frames > 0.9 * 60 * (seconds - 0.2), what + "~60 imagenes por segundo");
    check(c.wrong == 0, what + "todas de 960x720");
    check(st.frames == static_cast<uint64_t>(c.frames), what + "las imagenes que cuenta son las que entrega");
    check(st.queue_dropped == 0, what + "a ritmo real, ningun banco descartado");
}
}  // namespace

// medio segundo de VTX HDZero en `offset` Hz para radio_sim (scripts/radio-sim-test.sh), como lo graba "Grabar IQ"
bool write(const char *path, double offset) {
    kp::hdztx::Options o;
    o.status = kp::hdztx::vtx_byte(*o.mode);
    o.offset_hz = offset;
    kp::hdztx::Transmitter tx(o);
    std::vector<int16_t> raw(2 * kBank);
    FILE *f = std::fopen(path, "wb");
    bool ok = f != nullptr;
    for (int b = 0; ok && b < 2441; b++) {
        tx.next(raw.data(), nullptr, kBank);
        ok = std::fwrite(raw.data(), 4, kBank, f) == kBank;
    }
    return f && std::fclose(f) == 0 && ok;
}

int main(int argc, char **argv) {
    if (argc == 4 && std::string(argv[1]) == "--write") return write(argv[2], std::atof(argv[3])) ? 0 : 1;
    noise();
    modes();
    osd();
    lost_banks();
    if (argc >= 3) {
        recording(argv[1], std::atof(argv[2]), false);
        recording(argv[1], std::atof(argv[2]), true);
    } else std::printf("(sin grabacion real: solo ruido)\n");
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
