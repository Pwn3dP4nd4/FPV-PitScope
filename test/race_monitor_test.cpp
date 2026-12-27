// Seguimiento de carrera (src/race_monitor.cpp) con espectros sinteticos, sin adaptador.
//   race_monitor_test        todos los casos; sale con 1 si alguno falla
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "channel_advisor.h"
#include "race_evidence.h"
#include "race_monitor.h"

using namespace advisor;

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

std::vector<Bin> flat() {
    std::vector<Bin> b;
    for (double f = 5300.078; f < 6000; f += 0.15625) b.push_back(Bin{f, 0.5f, 3.f, 0.f});
    return b;
}
void add_block(std::vector<Bin> &b, double lo, double hi, float mean, float peak, float duty) {
    for (auto &x : b)
        if (x.mhz >= lo && x.mhz <= hi) {
            x.mean_db = mean;
            x.peak_db = peak;
            x.duty = duty;
        }
}
// un piloto en el aire: su senal en el espectro y en la lista del barrido
void fly(std::vector<Bin> &b, std::vector<Signal> &now, double mhz, float snr, bool digital = false) {
    const double half = digital ? kHdzBw / 2 : 8;
    add_block(b, mhz - half, mhz + half, 25, 25, 1);
    Signal s;
    s.mhz = mhz;
    s.bw_mhz = digital ? kHdzBw : 0;
    s.system = digital ? VideoSystem::HDZero : VideoSystem::Analog;
    s.snr_db = snr;
    now.push_back(s);
}

const Candidate R1{"R1", 5658, false}, R2{"R2", 5695, false}, R3{"R3", 5732, false}, R4{"R4", 5769, false},
    R5{"R5", 5806, false}, R6{"R6", 5843, false}, R7{"R7", 5880, false}, R8{"R8", 5917, false};
const std::vector<Candidate> kRace{R1, R3, R6, R8};  // reparto tipico de 4 en Raceband

std::vector<Candidate> raceband() { return {R1, R2, R3, R4, R5, R6, R7, R8}; }

// una carrera de n barridos; scene(sweep, bins, now, wifi) pone lo que hay en el aire en cada uno, cada
// sweepS segundos. averaged: de cuantos barridos es la media del espectro (el "Recordar" del analizador, en segundos)
using Scene = std::function<void(int, std::vector<Bin> &, std::vector<Signal> &, std::vector<Wifi> &)>;
void run(race::Monitor &m, int n, const Scene &scene, int averaged = 1, double sweepS = 3) {
    for (int sw = 0; sw < n; sw++) {
        auto b = flat();
        std::vector<Signal> now;
        std::vector<Wifi> wifi;
        scene(sw, b, now, wifi);
        m.update(b, averaged * sweepS, now, wifi, m.sweeps() * sweepS);
    }
}
// los cuatro de kRace volando con esta SNR
void four(std::vector<Bin> &b, std::vector<Signal> &now, float snr = 25) {
    for (const auto &c : kRace) fly(b, now, c.mhz, snr);
}
int index_of(const race::Monitor &m, const std::string &name, bool hdzero = false) {
    for (size_t i = 0; i < m.health().size(); i++)
        if (m.health()[i].ch.name == name && m.health()[i].ch.hdzero == hdzero) return static_cast<int>(i);
    return -1;
}
// el canal nuevo guarda la separacion minima con los demas fijados y con estas senales ajenas (lo que tiene una
// ajena pegada a su canal no se ve si cae bajo la portadora de un fijado)
bool fits(const race::Monitor &m, const race::Move &mv, const std::vector<Signal> &foreign) {
    for (size_t i = 0; i < m.health().size(); i++) {
        if (static_cast<int>(i) == mv.from) continue;
        if (std::fabs(m.health()[i].ch.mhz - mv.to.mhz) < min_spacing(m.health()[i].ch, mv.to)) return false;
    }
    for (const auto &s : foreign) {
        const Candidate f{"", s.mhz, s.digital(), s.digital() ? s.bw_mhz : 0};
        if (std::fabs(s.mhz - mv.to.mhz) < min_spacing(f, mv.to)) return false;
    }
    return true;
}
void show(const race::Monitor &m) {
    for (const auto &h : m.health())
        std::printf("    %s%s: %d barridos, visto %d, cortes %d, SNR %.1f/%.1f, intrusos %d, canal %.1f, "
                    "penal %.1f, calidad %.1f\n",
                    h.ch.name.c_str(), h.ch.hdzero ? "(hdz)" : "", h.sweeps, h.seen, h.lost, h.snr_med, h.snr_low,
                    h.intruders, h.channel_cost, h.penalty, h.quality);
}
void show(const std::optional<race::Move> &mv, const race::Monitor &m) {
    if (!mv) {
        std::printf("    -> sin recomendacion\n");
        return;
    }
    std::printf("    -> mover %s a %s (+%.1f dB, %s)\n", m.health()[mv->from].ch.name.c_str(), mv->to.name.c_str(),
                mv->gain_db, mv->cause == race::Cause::Intruder ? "intruso" : "interferencia");
}
}  // namespace

int main() {
    // video flojo: medido con el adaptador (2026-12-03, NTSC en R1) el sincronismo se pierde hacia 15-17 dB y el VTX
    // cerca da ~50; con video solo se vio de 15,6 dB para arriba. Un umbral de 12 no marcaba nunca un video flojo
    check(race::look(20, false) == race::Look::Bad && race::look(26, false) == race::Look::Fair &&
              race::look(30, false) == race::Look::Good,
          "video flojo: 20 dB flojo, 26 regular, 30 bueno");
    {
        // un VTX que se va calentando: R1 se aparta 4,5 MHz de su canal desde el barrido 10; R3, una sola vez
        // (un barrido suelto puede medir mal: no basta)
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int sw, auto &b, auto &now, auto &) {
            fly(b, now, R1.mhz + (sw >= 10 ? 4.5 : 0.5), 25);
            fly(b, now, R3.mhz + (sw == 5 ? 4 : 0), 25);
            fly(b, now, R6.mhz, 25);
            fly(b, now, R8.mhz - 2, 25);
        });
        const auto &r1 = m.health()[index_of(m, "R1")], &r3 = m.health()[index_of(m, "R3")],
                   &r8 = m.health()[index_of(m, "R8")];
        check(r1.drifted == 10 && std::abs(r1.drift_mhz - 4.5) < 0.01 && race::maybeHot(r1),
              "desvio: R1 a +4,5 MHz en 10 barridos, puede estar caliente");
        check(r3.drifted == 1 && !race::maybeHot(r3), "desvio: un barrido suelto no basta");
        check(r8.drifted == 0 && !race::maybeHot(r8), "desvio: a 2 MHz, nada");
    }
    {
        // carrera limpia: los cuatro se ven siempre, SNR 25; nada que mover
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int, auto &b, auto &now, auto &) { four(b, now); });
        std::printf("  carrera limpia:\n");
        show(m);
        bool ok = m.health().size() == 4 && m.sweeps() == 20;
        for (const auto &h : m.health())
            ok = ok && h.sweeps == 20 && h.seen == 20 && h.lost == 0 && h.intruders == 0 &&
                 std::fabs(h.snr_med - 25) < 0.5f && std::fabs(h.snr_low - 25) < 0.5f;
        check(ok, "carrera limpia: 20 barridos, todos vistos, SNR 25, sin cortes ni intrusos");
        bool clean = true;
        for (const auto &h : m.health()) clean = clean && h.channel_cost < 2 && h.quality > 20 && h.quality <= 25;
        check(clean, "su propia senal no cuenta como interferencia de su canal");
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(!mv, "carrera limpia: no recomienda mover a nadie");
    }
    {
        // lo medido: un VTX en R1 a 37 dB, muy cerca del adaptador, con sus bandas laterales encendiendose a rafagas
        // de 10 a 45 MHz a cada lado. Como en la ventana: lo fijado es mio (se quita antes de buscar redes WiFi, que
        // se recuerdan) y el monitor recibe el espectro tal cual. Antes salian WiFi 124-128 y 136-140, su canal a ~7
        // dB y se recomendaba mover a R1 a F3.
        race::Monitor m;
        m.start(kRace);
        WifiMemory mem;
        std::vector<Wifi> seenWifi;
        int sw = 0;
        run(m, 20, [&](int, auto &b, auto &now, auto &wifi) {
            for (auto &x : b) {
                const double d = std::fabs(x.mhz - R1.mhz);
                if (d <= 10) x = Bin{x.mhz, 37, 38, 1};
                else if (d <= 45) {
                    const float mean = std::max(0.5f, 8 - static_cast<float>(d - 10) * 0.2f);
                    x = Bin{x.mhz, mean, mean + 14, 0.1f};
                }
            }
            Signal r1;
            r1.mhz = R1.mhz;
            r1.snr_db = 37;
            now.push_back(r1);
            fly(b, now, R3.mhz, 25);
            fly(b, now, R6.mhz, 25);
            fly(b, now, R8.mhz, 25);
            auto masked = b;
            for (const auto &s : now) mask_signal(masked, s, now);
            const auto found = find_wifi(masked, Region::Eu, now);
            seenWifi.insert(seenWifi.end(), found.begin(), found.end());
            mem.update(found, now, 3.3 * sw++);
            wifi = mem.known(3.3 * (sw - 1));
        });
        std::printf("  mi VTX fuerte en R1 (%zu WiFi vistas):\n", seenWifi.size());
        show(m);
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(seenWifi.empty(), "las bandas laterales de un VTX fijado fuerte no salen como WiFi");
        check(m.health()[0].channel_cost < 2, "ni suben el coste de su propio canal");
        check(!mv, "y no se recomienda mover a ese piloto por su propia senal");
    }
    {
        // su piloto un poco desviado (R3 en 5734): sigue siendo el suyo, no un intruso
        race::Monitor m;
        m.start(kRace);
        run(m, 12, [](int, auto &b, auto &now, auto &) {
            fly(b, now, 5658, 25);
            fly(b, now, 5734, 25);
            fly(b, now, 5843, 25);
            fly(b, now, 5917, 25);
        });
        const auto &h = m.health()[1];
        check(h.seen == 12 && h.intruders == 0 && h.channel_cost < 2, "un piloto 2 MHz desviado es el de su canal");
    }
    {
        // cortes: R3 no se ve en los barridos 5-8; R6 aterriza en el 15 (el final no cuenta); R8 sale en el 3 (el
        // principio no cuenta)
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int sw, auto &b, auto &now, auto &) {
            fly(b, now, 5658, 25);
            if (sw < 5 || sw > 8) fly(b, now, 5732, 25);
            if (sw < 15) fly(b, now, 5843, 25);
            if (sw >= 3) fly(b, now, 5917, 25);
        });
        std::printf("  cortes:\n");
        show(m);
        const auto &h = m.health();
        check(h[1].seen == 16 && h[1].lost == 4, "R3: 4 barridos sin verlo entre medias = 4 cortes");
        check(h[2].seen == 15 && h[2].lost == 0, "R6: lo que falta al final (aterrizado) no son cortes");
        check(h[3].seen == 17 && h[3].lost == 0, "R8: lo que falta al principio (sin salir) no son cortes");
        check(m.worst() == 1, "el de peor video es el de los cortes (R3)");
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(!mv, "cortes con el canal limpio: no recomienda cambiar de canal");
    }
    {
        // su video se pierde (VTX tapado, medido con el adaptador 2026-12-04): la radio deja de listar a R1 a los 3
        // barridos, pero la media del espectro (de 20) aun lleva su portadora. Eso es suyo, no interferencia de su
        // canal: con ella se recomendaba "R1 -> R2 (+7 dB), Interferencia o Wi-Fi en su canal"
        const std::vector<Candidate> pins{R1};
        race::Monitor m;
        m.start(pins);
        run(m, 12, [](int sw, auto &b, auto &now, auto &) {
            if (sw < 5) fly(b, now, 5658, 35);
            else add_block(b, 5658 - 8, 5658 + 8, 25, 25, 1);  // ya no se lista, su media sigue ahi
        }, 20);
        std::printf("  R1 se pierde, su portadora sigue en la media:\n");
        show(m);
        check(m.health()[0].channel_cost < 2, "un fijado que deja de verse: su senal en la media no es interferencia");
        check(!m.suggest(raceband(), {}), "y no se recomienda moverlo de canal por ella");
        // pasado lo que abarca la media, lo que haya en su canal ya no es suyo: cuenta
        race::Monitor m2;
        m2.start(pins);
        run(m2, 30, [](int sw, auto &b, auto &now, auto &) {
            if (sw < 5) fly(b, now, 5658, 35);
            else if (sw >= 10) add_block(b, 5658 - 8, 5658 + 8, 25, 25, 1);
        }, 5);
        check(m2.health()[0].channel_cost > 3, "lo que hay en su canal mas alla de la media: cuenta");
    }
    {
        // lo mismo, pero antes de perderse se le vio flojo (SNR 7, medido: 17:15:31, lock 0,65): la media aun lleva
        // sus bandas laterales de cuando estaba a 44 dB, y con el anillo de alrededor sobre ellas su canal costaba
        // 3 dB ("Interferencia o Wi-Fi en su canal"). Se quita con la SNR mas alta que puede estar en la media
        race::Monitor m;
        m.start({R1});
        run(m, 14, [](int sw, auto &b, auto &now, auto &) {
            add_block(b, 5658 - 40, 5658 + 40, 14, 14, 1);  // sus bandas laterales (~30 dB por debajo)
            if (sw < 5) fly(b, now, 5658, 44);
            else if (sw < 7) fly(b, now, 5658, 7);
            else add_block(b, 5658 - 8, 5658 + 8, 25, 25, 1);
        }, 20);
        std::printf("  R1 fuerte, luego flojo, luego se pierde:\n");
        show(m);
        check(m.health()[0].channel_cost < 2, "visto flojo antes de perderse: sus bandas laterales tampoco cuentan");
    }
    {
        // SNR que va y viene: la mediana entre medias, el percentil 10 en lo peor
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int sw, auto &b, auto &now, auto &) {
            fly(b, now, 5658, 25);
            fly(b, now, 5732, 25);
            fly(b, now, 5843, sw % 2 ? 10.f : 25.f);
            fly(b, now, 5917, 25);
        });
        const auto &h = m.health()[2];
        check(h.snr_med >= 10 && h.snr_med <= 25 && h.snr_low <= 11 && h.snr_low >= 9,
              "SNR a ratos 10 y 25: mediana entre medias, percentil 10 en 10");
    }
    {
        // senal floja con el canal limpio: es el peor video, pero cambiar de canal no lo arregla
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int, auto &b, auto &now, auto &) {
            fly(b, now, 5658, 25);
            fly(b, now, 5732, 25);
            fly(b, now, 5843, 25);
            fly(b, now, 5917, 6);
        });
        std::printf("  R8 flojo (SNR 6):\n");
        show(m);
        check(m.worst() == 3, "el de SNR baja es el de peor video");
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(!mv, "senal floja con el canal limpio: no recomienda mover");
    }
    {
        // una ajena que se fue: su sitio sigue ocupado kForeignMemoryS, duren lo que duren los barridos. R3 tiene un
        // intruso todo el rato; otra senal en R4 solo hasta los 60 s
        const auto r4Free = [&](double sweepS, double goneS) {
            race::Monitor m;
            m.start(kRace);
            run(m, int((60 + goneS) / sweepS), [&](int sw, auto &b, auto &now, auto &) {
                four(b, now);
                add_block(b, 5725 - 8, 5725 + 8, 22, 22, 1);
                now.push_back({5725, 0, VideoSystem::Analog, "", 15});
                if (sw * sweepS < 60) now.push_back({5769, 0, VideoSystem::Analog, "", 15});
            }, 1, sweepS);
            const auto mv = m.suggest({R3, R4}, {});
            return mv && mv->to.name == "R4";
        };
        check(!r4Free(3, 24) && !r4Free(1.5, 24), "ajena que se fue hace 24 s: su canal aun no se propone");
        check(r4Free(3, 36) && r4Free(1.5, 36), "hace 36 s: ya si, con barridos de 3 s o de 1,5 s");
    }
    {
        // un intruso: desde el barrido 4, alguien enciende un VTX en 5748 (16 MHz por encima de R3, se solapan)
        race::Monitor m;
        m.start(kRace);
        const Signal intruder{5748, 0, VideoSystem::Analog, "", 15};
        const Scene scene = [&](int sw, auto &b, auto &now, auto &) {
            four(b, now);
            if (sw >= 4) {
                add_block(b, 5748 - 8, 5748 + 8, 22, 22, 1);
                now.push_back(intruder);
            }
        };
        run(m, 9, scene);
        check(!m.suggest(raceband(), {}), "con menos de kMinSweeps barridos no recomienda nada");
        run(m, 11, [&](int sw, auto &b, auto &now, auto &w) { scene(sw + 9, b, now, w); });
        std::printf("  intruso en 5748:\n");
        show(m);
        const int r3 = index_of(m, "R3");
        check(m.health()[r3].intruders == 16, "R3: 16 barridos con la senal ajena encima");
        bool others = true;
        for (size_t i = 0; i < m.health().size(); i++)
            if (static_cast<int>(i) != r3) others = others && m.health()[i].intruders == 0;
        check(others, "a los demas no les cuenta como intruso");
        check(m.worst() == r3, "el del intruso es el de peor video");
        // el intruso cuenta una vez: en intruders, no tambien su energia en la interferencia del canal
        const auto &h3 = m.health()[r3];
        const float intr = race::kIntruderCost * 16 / 20;
        check(h3.channel_cost < 2 && std::fabs(h3.penalty - (h3.channel_cost + intr)) < 0.1f,
              "la energia del intruso no se suma tambien a la interferencia del canal");
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(mv && mv->from == r3 && mv->cause == race::Cause::Intruder, "recomienda mover a R3, por el intruso");
        check(mv && mv->to.name != "R3" && !mv->to.hdzero && fits(m, *mv, {intruder}),
              "a un canal analogico libre, separado de los demas fijados y del intruso");
        check(mv && mv->gain_db >= race::kMoveMinGainDb, "con una mejora de al menos kMoveMinGainDb");
        check(mv && mv->gain_db <= intr + 0.5f, "y la mejora no pasa de lo que quita el intruso (no cuenta doble)");
        // con todas las bandas hay canales pegados al suyo (A8 5725, B2 5752...): ninguno a menos de la separacion
        // minima del intruso, aunque bajo la portadora de R3 el espectro se vea limpio
        const auto all = m.suggest(analog_channels("ABEFR"), {});
        show(all, m);
        check(all && all->from == r3 && fits(m, *all, {intruder}), "con todas las bandas, tampoco pegado al intruso");
        // se cambia: lo suyo vuelve a empezar, lo de los demas sigue
        if (mv) {
            m.moved(mv->from, mv->to);
            const auto &h = m.health()[mv->from];
            check(h.ch.name == mv->to.name && h.sweeps == 0 && h.seen == 0 && h.intruders == 0 &&
                      m.health()[0].sweeps == 20 && m.sweeps() == 20,
                  "moved(): el movido empieza de cero, los demas conservan lo suyo");
        } else {
            check(false, "moved(): el movido empieza de cero, los demas conservan lo suyo");
        }
    }
    {
        // dos senales que casan con R3 (su piloto en 5732 y otro en 5735): la mas cercana es su piloto, la otra un
        // intruso
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int, auto &b, auto &now, auto &) {
            four(b, now);
            now.push_back(Signal{5735, 0, VideoSystem::Analog, "", 12});
        });
        const auto &h = m.health()[1];
        std::printf("  dos senales en R3: visto %d, SNR %.1f, intrusos %d\n", h.seen, h.snr_med, h.intruders);
        check(h.seen == 20 && std::fabs(h.snr_med - 25) < 0.5f && h.intruders == 20,
              "dos senales en un fijado: la mas cercana es su piloto, la otra intruso");
        // y cual es: en la prueba con el adaptador (2026-12-16) el informe decia "otro emitiendo en su canal" sin
        // poder saber si era el propio VTX visto dos veces
        check(h.now_intruder && std::fabs(h.now_intruder->mhz - 5735) < 0.01 &&
                  h.now_intruder->system == VideoSystem::Analog,
              "el intruso del ultimo barrido: su frecuencia y su tipo");
        check(!m.health()[0].now_intruder, "sin intruso, nada");
    }
    {
        // un intruso intermitente en 5748: sale 2 barridos de cada 3 y en el ultimo no esta. Con todas las bandas,
        // el canal nuevo guarda igual la separacion con el (se recuerdan las ajenas de los ultimos barridos)
        race::Monitor m;
        m.start(kRace);
        const Signal intruder{5748, 0, VideoSystem::Analog, "", 15};
        run(m, 20, [&](int sw, auto &b, auto &now, auto &) {
            four(b, now);
            if (sw % 3 != 1) {
                add_block(b, 5748 - 8, 5748 + 8, 22, 22, 1);
                now.push_back(intruder);
            }
        });
        const auto mv = m.suggest(analog_channels("ABEFR"), {});
        std::printf("  intruso intermitente en 5748:\n");
        show(mv, m);
        check(mv && mv->from == 1 && fits(m, *mv, {intruder}),
              "intruso intermitente (no esta en el ultimo barrido): tampoco pegado a el");
    }
    {
        // dos con problemas a la vez: intruso en R3 (5748) y otro en R8 (5900). Una recomendacion por canal, y los
        // canales nuevos compatibles entre si (no los dos al mismo sitio), con los demas fijados y con los intrusos
        race::Monitor m;
        m.start(kRace);
        const Signal i3{5748, 0, VideoSystem::Analog, "", 15}, i8{5900, 0, VideoSystem::Analog, "", 15};
        run(m, 20, [&](int, auto &b, auto &now, auto &) {
            four(b, now);
            add_block(b, 5748 - 8, 5748 + 8, 22, 22, 1);
            add_block(b, 5900 - 8, 5900 + 8, 22, 22, 1);
            now.push_back(i3);
            now.push_back(i8);
        });
        const auto all = m.suggest_all(analog_channels("ABEFR"), {});
        std::printf("  intrusos en R3 y R8:");
        for (const auto &mv : all)
            std::printf(" %s->%s (+%.0f)", m.health()[mv.from].ch.name.c_str(), mv.to.name.c_str(), mv.gain_db);
        std::printf("\n");
        bool both = all.size() == 2 && ((all[0].from == 1 && all[1].from == 3) || (all[0].from == 3 && all[1].from == 1));
        check(both, "dos canales con problemas: una recomendacion para cada uno");
        bool ok = both;
        if (both) {
            // el reparto despues de aplicar las dos: todos separados entre si y de los intrusos
            std::vector<Candidate> after;
            for (size_t i = 0; i < m.health().size(); i++) after.push_back(m.health()[i].ch);
            for (const auto &mv : all) after[mv.from] = mv.to;
            for (size_t a = 0; a < after.size(); a++)
                for (size_t b = a + 1; b < after.size(); b++)
                    ok = ok && std::fabs(after[a].mhz - after[b].mhz) >= min_spacing(after[a], after[b]);
            for (const auto &mv : all) ok = ok && fits(m, mv, {i3, i8});
        }
        check(ok, "los canales nuevos son compatibles entre si, con los demas y con los intrusos");
        const auto one = m.suggest(analog_channels("ABEFR"), {});
        check(one && both && one->from == all[0].from && one->to.name == all[0].to.name,
              "suggest() es la primera de suggest_all() (la del peor video)");
    }
    {
        // la misma energia encima de R3 sin que el barrido la detecte como senal: no es intruso, pero sigue
        // contando como interferencia de su canal (solo se quita la de las senales ajenas detectadas)
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int, auto &b, auto &now, auto &) {
            four(b, now);
            add_block(b, 5748 - 8, 5748 + 8, 22, 22, 1);
        });
        const auto &h = m.health()[1];
        check(h.intruders == 0 && h.channel_cost > 3, "energia ajena sin senal detectada: cuenta como interferencia");
    }
    {
        // una red WiFi con trafico encima de R2 (canal 140, 5700): la interferencia la da la red recordada (debajo
        // de la portadora del piloto no se ve)
        const std::vector<Candidate> pins{R2, R4, R6, R8};
        Wifi w140;
        w140.ch = 140;
        w140.mhz = 5700;
        w140.peak_db = 30;
        w140.mean_db = 8;
        w140.duty = 0.3f;
        w140.block_lo = 5690;
        w140.block_hi = 5710;
        w140.traffic = true;
        race::Monitor m;
        m.start(pins);
        run(m, 20, [&](int, auto &b, auto &now, auto &wifi) {
            add_block(b, 5700 - 8.3, 5700 + 8.3, 8, 30, 0.3f);
            for (const auto &c : pins) fly(b, now, c.mhz, 25);
            wifi.push_back(w140);
        });
        std::printf("  WiFi 140 encima de R2:\n");
        show(m);
        check(m.health()[0].channel_cost > m.health()[1].channel_cost + 3, "R2 bajo la red: su canal cuesta mas");
        check(m.worst() == 0, "R2 es el de peor video");
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(mv && mv->from == 0 && mv->cause == race::Cause::Interference && mv->gain_db >= race::kMoveMinGainDb,
              "recomienda mover a R2, por interferencia");
        check(mv && mv->to.name != "R2" && fits(m, *mv, {}) && std::fabs(mv->to.mhz - 5700) >= 10 + kWifiOccupied / 2,
              "a un canal fuera de la red y separado de los demas");
    }
    {
        // dos problemas: WiFi en R2 (poco) e intruso en R6 (mucho): primero el peor
        const std::vector<Candidate> pins{R2, R4, R6, R8};
        Wifi w140;
        w140.ch = 140;
        w140.mhz = 5700;
        w140.peak_db = 30;
        w140.mean_db = 8;
        w140.block_lo = 5690;
        w140.block_hi = 5710;
        w140.traffic = true;
        const Signal intruder{5859, 0, VideoSystem::Analog, "", 15};
        race::Monitor m;
        m.start(pins);
        run(m, 20, [&](int, auto &b, auto &now, auto &wifi) {
            for (const auto &c : pins) fly(b, now, c.mhz, 25);
            add_block(b, 5859 - 8, 5859 + 8, 22, 22, 1);
            now.push_back(intruder);
            wifi.push_back(w140);
        });
        std::printf("  WiFi en R2 e intruso en R6:\n");
        show(m);
        const auto mv = m.suggest(raceband(), {});
        show(mv, m);
        check(mv && mv->from == 2 && mv->cause == race::Cause::Intruder && fits(m, *mv, {intruder}),
              "con dos problemas, primero el de peor video (R6, intruso)");
    }
    {
        // un fijado cuyo piloto no sale nunca: ni es el peor ni se recomienda moverlo
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int, auto &b, auto &now, auto &) {
            fly(b, now, 5658, 25);
            fly(b, now, 5732, 25);
            fly(b, now, 5843, 20);
            add_block(b, 5917 - 8, 5917 + 8, 22, 22, 1);  // alguien ajeno encima de R8, que no ha salido
            now.push_back(Signal{5925, 0, VideoSystem::Analog, "", 15});
        });
        check(m.health()[3].seen == 0 && m.worst() == 2, "un fijado que no sale no es el peor (el peor es R6)");
        const auto mv = m.suggest(raceband(), {});
        check(!mv || mv->from != 3, "ni se recomienda mover a uno que no ha salido");
    }
    {
        // HDZero fijado (R4, 27 MHz) y un analogico ajeno encima, casi en su centro: otro sistema = intruso
        const Candidate h4{"R4", 5769, true, kHdzBw};
        const std::vector<Candidate> pins{R1, h4, R8};
        const Signal intruder{5772, 0, VideoSystem::Analog, "", 15};
        race::Monitor m;
        m.start(pins);
        run(m, 20, [&](int sw, auto &b, auto &now, auto &) {
            fly(b, now, 5658, 25);
            fly(b, now, 5770, 14, true);
            fly(b, now, 5917, 25);
            if (sw >= 2) now.push_back(intruder);  // su senal queda dentro de la del HDZero en el espectro
        });
        std::printf("  analogico ajeno sobre el HDZero R4:\n");
        show(m);
        const int hi = index_of(m, "R4", true);
        check(hi >= 0 && m.health()[hi].seen == 20 && m.health()[hi].intruders == 18,
              "el HDZero se reconoce como suyo; el analogico encima es intruso");
        std::vector<Candidate> hz;
        for (const auto &c : raceband()) hz.push_back(Candidate{c.name, c.mhz, true, kHdzBw});
        const auto mv = m.suggest(raceband(), hz);
        show(mv, m);
        check(mv && mv->from == hi && mv->to.hdzero && mv->to.name != "R4" && fits(m, *mv, {intruder}),
              "recomienda mover el HDZero a otro canal HDZero libre");
    }
    {
        // como en una carrera real: el espectro va cada ~3 s pero los pilotos solo se miden cada ~14 s. Entre medias
        // siguen en el aire (fresh = false, con la SNR vieja o 0): su portadora no es interferencia ni un corte
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [](int sw, auto &b, auto &now, auto &) {
            four(b, now, 25);
            for (auto &s : now) {
                s.fresh = sw % 5 == 0;
                if (!s.fresh) s.snr_db = 0;
            }
        });
        bool ok = true;
        for (const auto &h : m.health())
            ok = ok && h.seen == 20 && h.lost == 0 && h.channel_cost < 2 && h.snr_low >= 24;
        check(ok, "pilotos medidos 1 de cada 5 barridos: sin cortes, sin interferencia, SNR de las medidas");
        check(!m.suggest(raceband(), {}), "pilotos medidos 1 de cada 5 barridos: no recomienda mover a nadie");
    }
    {
        // un DJI (digital, 18 MHz) justo debajo de R1 sin pisarlo: su borde a 3 MHz del de R1 (5648). Medido en una
        // carrera real: lo que derramaba dentro de R1 quedaba tapado con la senal del propio piloto de R1 y no
        // contaba para nada
        const auto dji = [](double mhz) {
            Signal s;
            s.mhz = mhz;
            s.bw_mhz = 18;
            s.system = VideoSystem::Dji;
            s.snr_db = 15;
            return s;
        };
        race::Monitor m;
        m.start(kRace);
        run(m, 20, [&](int, auto &b, auto &now, auto &) {
            four(b, now);
            add_block(b, 5627, 5645, 15, 15, 1);
            now.push_back(dji(5636));
        });
        const int r1 = index_of(m, "R1");
        check(r1 >= 0 && m.health()[r1].intruders == 20, "DJI a 3 MHz del borde de R1: cuenta como intruso de R1");
        bool others = true;
        for (size_t i = 0; i < m.health().size(); i++)
            if (static_cast<int>(i) != r1) others = others && m.health()[i].intruders == 0;
        check(others, "DJI junto a R1: a los demas no les cuenta");

        race::Monitor far;
        far.start(kRace);
        run(far, 20, [&](int, auto &b, auto &now, auto &) {
            four(b, now);
            add_block(b, 5617, 5635, 15, 15, 1);
            now.push_back(dji(5626));
        });
        check(far.health()[index_of(far, "R1")].intruders == 0, "DJI a 13 MHz del borde de R1: no es intruso");

        race::Monitor an;
        an.start(kRace);
        run(an, 20, [&](int, auto &b, auto &now, auto &) {
            four(b, now);
            fly(b, now, 5625, 15);  // analogico a 3 MHz del borde: solo cuenta si lo pisa (como antes)
        });
        check(an.health()[index_of(an, "R1")].intruders == 0, "analogico a 3 MHz del borde de R1: no es intruso");
    }
    {
        // 8 fijados (toda Raceband) con todas las bandas como alternativa: update y suggest caben en el segundo
        // que hay entre barridos (hilo de la GUI)
        race::Monitor m;
        m.start(raceband());
        const auto t0 = std::chrono::steady_clock::now();
        run(m, 20, [](int, auto &b, auto &now, auto &) {
            for (const auto &c : raceband()) fly(b, now, c.mhz, 25);
            now.push_back(Signal{5748, 0, VideoSystem::Analog, "", 15});
        });
        const double up = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20;
        const auto t1 = std::chrono::steady_clock::now();
        const auto mv = m.suggest(analog_channels("ABEFRL"), hdzero_channels("ABEFRL"));
        const double sg = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        std::printf("  8 fijados: update %.1f ms/barrido, suggest %.0f ms\n", up, sg);
        check(up < 50 && sg < 150, "8 fijados: update < 50 ms, suggest < 150 ms");
        (void)mv;
    }
    {
        // auto-inicio: cuantos fijados tienen a su piloto en el aire
        using advisor::Signal;
        const std::vector<Signal> none;
        check(race::present(kRace, none) == 0, "present: nadie en el aire = 0");
        std::vector<Signal> two{Signal{kRace[0].mhz + 2, 0, VideoSystem::Analog, "", 20},
                                Signal{kRace[2].mhz, 0, VideoSystem::Analog, "", 20}};
        check(race::present(kRace, two) == 2, "present: dos pilotos (uno desviado 2 MHz) = 2");
        two.push_back(Signal{kRace[0].mhz - 1, 0, VideoSystem::Analog, "", 20});  // otro en el mismo canal: no suma
        check(race::present(kRace, two) == 2, "present: dos senales en el mismo canal cuentan una vez");
        // un digital en un canal analogico: no es el suyo
        two.push_back(Signal{kRace[1].mhz, 13.5, VideoSystem::HDZero, "", 20});
        two.push_back(Signal{kRace[3].mhz + 20, 0, VideoSystem::Analog, "", 20});  // lejos de todos
        check(race::present(kRace, two) == 2, "present: otro sistema o lejos de los fijados no cuenta");
    }
    {
        // pasar lista: el piloto de cada fijado y, si falta, que senales del aire sin fijar podrian ser la suya
        using advisor::Signal;
        using Idx = std::vector<int>;
        const Candidate r1{"R1", 5658, false}, r3{"R3", 5732, false}, h6{"R6", 5843, true};
        const Signal onR1{5659, 0, VideoSystem::Analog, "", 20}, onF4{5800, 0, VideoSystem::Analog, "", 20},
            hdzF1{5740, 27, VideoSystem::HDZero, "", 20}, dji{5800, 20, VideoSystem::Dji, "", 20};
        const auto is = [](const race::Seat &s, int pilot, const Idx &maybe) {
            return s.pilot == pilot && s.maybe == maybe;
        };
        auto c = race::roll_call({r1, r3}, {});
        check(c.size() == 2 && is(c[0], -1, {}) && is(c[1], -1, {}), "lista: nadie en el aire, faltan todos");
        c = race::roll_call({r1, r3}, {onF4, onR1});
        check(is(c[0], 1, {}) && is(c[1], -1, {0}), "lista: falta R3 y hay un analogico sin fijar");
        c = race::roll_call({r1}, {onR1, onF4});
        check(is(c[0], 0, {}), "lista: sin nadie que falte, una senal ajena no se pregunta");
        c = race::roll_call({r1, r3}, {onR1, hdzF1, dji});
        check(is(c[1], -1, {}), "lista: una digital no puede ser el analogico que falta");
        c = race::roll_call({r1, r3, h6}, {onR1, onF4, hdzF1, dji});
        check(is(c[1], -1, {1}) && is(c[2], -1, {2}), "lista: a cada uno que falta, solo las de su sistema");
        c = race::roll_call({r1, r3}, {Signal{5655, 0, VideoSystem::Analog, "", 20}, onR1});
        check(is(c[0], 1, {}) && is(c[1], -1, {}), "lista: dos en el mismo canal, la mas cercana; la otra no es de nadie");
    }
    {
        // inicio y fin automaticos (race::AutoRun): esperar a los pilotos, empezar, y parar cuando ya no queda ninguno
        using advisor::Signal;
        using Phase = race::AutoRun::Phase;
        // en el aire, los pilotos de estos fijados (por su indice en kRace), cada uno en su canal
        const auto on = [](std::initializer_list<int> pins) {
            std::vector<Signal> s;
            for (int i : pins) s.push_back(Signal{kRace[size_t(i)].mhz, 0, VideoSystem::Analog, "", 20});
            return s;
        };
        race::AutoRun a;
        check(a.phase() == Phase::Idle, "auto: sin carrera al principio");
        a.arm();
        check(a.phase() == Phase::Armed, "auto: armada, espera a los pilotos");
        check(!a.waiting(kRace, on({0}), 2) && a.present() == 1, "auto: uno de dos en el aire, sigue esperando (1)");
        check(a.waiting(kRace, on({0, 2}), 2) && a.present() == 2, "auto: los dos en el aire, hay que empezar");
        a.disarm();
        check(a.phase() == Phase::Idle && a.present() == 0, "auto: desarmada, sin carrera y sin contar a nadie");
        a.start(100);
        a.arm();
        check(a.phase() == Phase::Running, "auto: en marcha, armar no hace nada");
        const std::vector<Candidate> two{kRace[0], kRace[1]};
        // en marcha, con R1 y R3 fijados. Nadie despega -> no para sola (recien empezada a mano)
        check(!a.flying(two, {}, 300, true).stop, "auto: sin haber visto a nadie, no para sola");
        check(!a.flying(two, on({0, 1}), 310, true).stop, "auto: con pilotos en el aire, sigue");
        // R3 aterriza a los 310 y R1 sigue: a los 60 s se avisa una vez de que solo queda R1 (no para sola)
        check(a.flying(two, on({0}), 369, true).lingering.empty(), "auto: aun no hace 60 s que aterrizo R3");
        const auto lingering = a.flying(two, on({0}), 370, true).lingering;
        check(lingering == std::vector<int>{0}, "auto: los demas aterrizados y R1 en el aire: se avisa de R1");
        check(a.flying(two, on({0}), 380, true).lingering.empty(), "auto: el aviso, una vez");
        // R1 tambien aterriza a los 380: para sola a los 60 s, y no antes; sin parar sola, nunca
        check(!a.flying(two, {}, 439, true).stop, "auto: 59 s sin nadie, sigue");
        check(!a.flying(two, {}, 440, false).stop, "auto: sin parar sola, sigue");
        check(a.flying(two, {}, 440, true).stop, "auto: 60 s sin nadie, para sola");
        a.stop();
        check(a.phase() == Phase::Idle, "auto: parada");
        // otra carrera: lo de la anterior no cuenta
        a.start(1000);
        check(!a.flying(two, {}, 2000, true).stop, "auto: otra carrera, sin haber visto a nadie en ella: sigue");
        // otros fijados: lo de cada uno vuelve a empezar (R3 visto antes del cambio no cuenta como aterrizado)
        a.flying(two, on({0, 1}), 2000, true);
        a.pinsChanged();
        check(a.flying(two, on({0}), 2100, true).lingering.empty(),
              "auto: otros fijados, el aterrizado de antes no cuenta");
    }
    {
        // una mejora por debajo de kMoveMinGainDb no da cambio de canal. Un intruso encima de R1 en 2 de 16
        // barridos: penalizacion ~ 20 * 2/16 = 2.5 dB
        race::Monitor m;
        m.start({R1, R8});
        run(m, 16, [](int sw, auto &b, auto &now, auto &) {
            fly(b, now, R1.mhz, 25);
            fly(b, now, R8.mhz, 25);
            if (sw < 2) now.push_back(Signal{5661, 0, VideoSystem::Analog, "", 15});  // encima de R1 (no el suyo)
        });
        std::printf("    R1: penalizacion %.2f dB\n", m.health()[0].penalty);
        check(m.suggest_all({R1, R3, R8}, {}).empty(), "mejora por debajo de kMoveMinGainDb: no hay cambio de canal");
    }
    {
        // mis pilotos (marcados, sin canal fijado) que ya estan en un canal recomendado: mismo sistema y cerca
        const auto pick = [](const Candidate &c, bool pinned = false) {
            Pick p;
            p.r.ch = c;
            p.pinned = pinned;
            return p;
        };
        const auto sig = [](double mhz, bool digital = false) {
            Signal s;
            s.mhz = mhz;
            s.system = digital ? VideoSystem::HDZero : VideoSystem::Analog;
            return s;
        };
        const Candidate hdzR3{"R3", 5732, true, kHdzBw};
        const std::vector<Pick> picks{pick(R1), pick(R3, true), pick(hdzR3), pick(R6)};
        // 5660: en R1; 5733 analogico: R3 esta fijado (no cuenta) y el de HDZero es otro sistema; 5800: en ninguno;
        // 5845 y 5841: los dos en R6
        const auto on = race::already_on(picks, {sig(5660), sig(5733), sig(5800), sig(5845), sig(5841)});
        check(on.size() == picks.size(), "already_on: una lista por recomendacion");
        check(on.size() == 4 && on[0] == std::vector<int>{0}, "already_on: el de 5660 MHz esta en R1");
        check(on.size() == 4 && on[1].empty() && on[2].empty(),
              "already_on: un canal fijado o de otro sistema no cuenta");
        check(on.size() == 4 && on[3] == std::vector<int>({3, 4}), "already_on: dos mios cerca de R6, los dos");
        Signal dji = sig(5731);
        dji.system = VideoSystem::Dji;
        const auto other = race::already_on(picks, {dji});
        check(other.size() == 4 && other[2].empty(), "already_on: un DJI en el R3 de HDZero no es suyo");
        const auto hdz = race::already_on(picks, {sig(5731, true)});
        check(hdz.size() == 4 && hdz[2] == std::vector<int>{0}, "already_on: un HDZero en el R3 de HDZero");
    }
    {
        // como se ha visto cada piloto en el ultimo barrido (para la prueba visual): R1 con SNR 8, R3 con un intruso
        // en 5748, R6 con 26 (entre kLowSnrDb y kLowSnrDb + kRecoverDb), R8 con 45; un barrido despues, R3 no esta
        // y la SNR de R8 es de antes
        race::Monitor m;
        m.start(kRace);
        run(m, 1, [](int, auto &b, auto &now, auto &) {
            fly(b, now, R1.mhz, 8);
            fly(b, now, R3.mhz, 25);
            fly(b, now, 5748, 20);
            fly(b, now, R6.mhz, 26);
            fly(b, now, R8.mhz, 45);
        });
        const auto &h = m.health();
        check(h[0].now == race::Look::Bad && std::fabs(h[0].now_db - 8) < 0.01f, "ahora: SNR 8 -> flojo, nota 8");
        check(h[1].now == race::Look::Bad && std::fabs(h[1].now_db - (25 - race::kIntruderCost)) < 0.01f,
              "ahora: un intruso encima -> flojo, nota SNR - kIntruderCost");
        check(h[2].now == race::Look::Fair, "ahora: SNR 26 -> regular (ni empeora ni se recupera)");
        check(h[3].now == race::Look::Good && std::fabs(h[3].now_db - 45) < 0.01f, "ahora: SNR 45 -> bien");
        run(m, 1, [](int, auto &b, auto &now, auto &) {
            fly(b, now, R1.mhz, 8);
            fly(b, now, R8.mhz, 45);
            now.back().fresh = false;
        });
        check(m.health()[3].now == race::Look::Unknown, "ahora: su SNR es de antes -> sin medir");
        check(m.health()[1].now == race::Look::Unknown, "ahora: su piloto no se ve -> sin medir");
    }
    {
        // prueba visual: una imagen por empeoramiento, la del peor momento
        using race::Look;
        race::Evidence e;
        e.start(2);
        check(e.sweep(0, Look::Good, 25, true) == -1 && e.episodes(0) == 0, "evidencia: bien -> no se guarda nada");
        check(e.sweep(0, Look::Bad, 9, true) == 0 && e.open(0), "evidencia: empeora -> episodio 0, se guarda");
        check(e.sweep(0, Look::Bad, 10, true) == -1, "evidencia: en el mismo episodio, una menos mala no");
        check(e.sweep(0, Look::Bad, 6, true) == 0, "evidencia: una peor sustituye a la del episodio");
        check(e.sweep(0, Look::Fair, 13, true) == -1 && e.open(0), "evidencia: regular -> sigue el episodio");
        check(e.sweep(0, Look::Unknown, 0, false) == -1 && e.open(0), "evidencia: sin medir -> sigue el episodio");
        check(e.sweep(0, Look::Bad, 7, true) == -1 && e.episodes(0) == 1,
              "evidencia: vuelve a empeorar sin haberse recuperado -> el mismo episodio");
        check(e.sweep(0, Look::Good, 20, true) == -1 && !e.open(0), "evidencia: se recupera -> se cierra");
        check(e.sweep(0, Look::Bad, 11, true) == 1 && e.episodes(0) == 2,
              "evidencia: empeora otra vez -> episodio 1, aunque sea menos mala que la del 0");
        check(e.episodes(1) == 0, "evidencia: cada piloto lleva lo suyo");
        // sin imagen al empeorar: se queda la primera que llegue en el episodio, aunque sea de un momento regular
        check(e.sweep(1, Look::Bad, 5, false) == -1 && e.open(1), "evidencia: empeora sin imagen -> abierto, nada");
        check(e.sweep(1, Look::Fair, 13, true) == 0, "evidencia: la primera imagen del episodio, aunque sea regular");
        check(e.sweep(1, Look::Bad, 14, true) == 0, "evidencia: una floja cambia a la regular (nota mas alta)");
        check(e.sweep(1, Look::Fair, 12, true) == -1, "evidencia: una regular ya no cambia a una floja");
        e.moved(1);
        check(!e.open(1) && e.sweep(1, Look::Bad, 8, true) == 1,
              "evidencia: cambiado de canal -> el siguiente empeoramiento es otro episodio");
        // limpiado el historial (sus imagenes se van) en pleno empeoramiento: la siguiente imagen vuelve a valer
        e.forgetImages();
        check(e.open(1) && e.sweep(1, Look::Bad, 10, true) == 1 && e.episodes(1) == 2,
              "evidencia: sin las imagenes, la siguiente del mismo episodio se guarda aunque sea menos mala");
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
