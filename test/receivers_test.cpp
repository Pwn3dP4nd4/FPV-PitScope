// Reparto de receptores (src/receivers.cpp): que radio hace cada cosa con un RTL8812BU y placas ESP32-C5.
//   receivers_test        todos los casos; sale con 1 si alguno falla
#include <cstdio>
#include <string>
#include <vector>

#include "receivers.h"

using namespace receivers;

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

constexpr Receiver Rtl = Receiver::Rtl8812bu, C5 = Receiver::Esp32c5, None = Receiver::None;
const Request video{Task::Video}, a58{Task::Analyzer58}, a24{Task::Analyzer24};

Request keeping(Request r, Receiver on) {
    r.keep = on;
    return r;
}
Request preferring(Request r, Prefer p) {
    r.prefer = p;
    return r;
}
bool is(const Plan &p, std::vector<Receiver> want) { return p.receivers == want; }

void onlyRtl() {
    const Connected rtl{true, 0};
    check(is(assign(rtl, {video}, 0), {Rtl}), "solo RTL: el video va con el RTL");
    check(is(assign(rtl, {a58}, 0), {Rtl}), "solo RTL: el analizador de 5,8 va con el RTL");
    check(is(assign(rtl, {a58, video}, 0), {Rtl, None}), "solo RTL: el analisis va antes que el video (como hoy)");
    check(is(assign(rtl, {a24, a58}, 0), {Rtl, None}), "solo RTL: un analizador a la vez");
}

void rtlAndC5() {
    const Connected both{true, 1};
    check(is(assign(both, {a58, video}, 0), {C5, Rtl}), "RTL+C5: analizar y ver video a la vez");
    check(is(assign(both, {video, a58}, 0), {Rtl, C5}), "RTL+C5: igual con el video primero");
    check(is(assign(both, {a24}, 0), {Rtl}), "RTL+C5: con el RTL libre, el analizador mide con el");
    check(is(assign(both, {a58, a24}, 0), {C5, Rtl}), "RTL+C5: los dos analizadores a la vez (el de 2,4, con el RTL)");
    check(is(assign(both, {a58, a24, video}, 0), {C5, Rtl, None}), "RTL+C5: si no cabe todo, gana el orden");
    check(is(assign(Connected{true, 2}, {a58, a24, video}, 0), {C5, Rtl, None}),
          "RTL+2 C5: el de 2,4 y el video quieren el RTL; gana el orden");
    check(is(assign(both, {preferring(a24, Prefer::Esp32c5)}, 0), {None}),
          "RTL+C5: el de 2,4 forzado al C5, no se puede");
}

void onlyC5() {
    const Connected c5{false, 1};
    check(is(assign(c5, {video}, 0), {C5}), "solo C5: el video, con el C5 (en blanco y negro)");
    check(is(assign(c5, {a58, video}, 0), {C5, None}), "solo C5: una cosa a la vez; el analisis va antes");
    check(is(assign(c5, {a58}, 0), {C5}), "solo C5: el analizador mide con el C5");
    check(is(assign(c5, {a24}, 0), {None}), "solo C5: el analizador de 2,4 GHz aun no (va con el RTL)");
    check(is(assign(Connected{}, {video, a58, a24}, 0), {None, None, None}), "nada conectado: nada");
}

void tasks() {
    check(canDo(Rtl, Task::Video) && canDo(Rtl, Task::Analyzer58) && canDo(Rtl, Task::Analyzer24),
          "el RTL hace las tres cosas");
    check(canDo(C5, Task::Analyzer58) && canDo(C5, Task::Video), "el C5: el analizador de 5,8 GHz y el video");
    check(!canDo(C5, Task::Analyzer24), "el C5: el analizador de 2,4 GHz aun no");
    check(!canDo(None, Task::Analyzer58), "sin radio, nada");
}

void keep() {
    const Connected both{true, 1};
    check(is(assign(both, {keeping(a58, Rtl), video}, 0), {Rtl, None}),
          "lo que ya mide sigue en su radio aunque el video se quede sin ella");
    check(is(assign(both, {video, keeping(a58, Rtl)}, 0), {None, Rtl}), "tambien si el video va antes en la lista");
    check(is(assign(Connected{true, 0}, {keeping(a58, C5)}, 0), {Rtl}), "si su radio ya no esta, se le busca otra");
}

void prefer() {
    const Connected both{true, 1};
    check(is(assign(both, {preferring(a58, Prefer::Esp32c5)}, 0), {C5}), "forzar el C5 con el RTL libre");
    check(is(assign(Connected{true, 0}, {preferring(a24, Prefer::Esp32c5)}, 0), {None}), "forzar el C5 sin C5: nada");
    check(is(assign(both, {preferring(a58, Prefer::Rtl8812bu), video}, 0), {Rtl, None}),
          "forzar el RTL: el video se queda sin el");
    check(is(assign(both, {preferring(video, Prefer::Esp32c5)}, 0), {Rtl}), "el video no usa la preferencia");
    check(is(assign(both, {keeping(a24, Rtl), video}, 0), {Rtl, None}),
          "con el RTL, el video siempre con el (aunque haya un C5 libre: la ventana ve el de una sola radio)");
}

void shots() {
    const Connected rtl3{true, 3};
    check(assign(rtl3, {video, a58}, 4).shotC5 == 2, "los C5 que sobran, a los pilotos fijados");
    check(assign(rtl3, {video, a58}, 1).shotC5 == 1, "como mucho uno por canal fijado");
    check(assign(rtl3, {video}, 0).shotC5 == 0, "sin canales fijados, ninguno");
    check(assign(Connected{true, 0}, {}, 3).shotC5 == 0, "sin C5, ninguno");
}

// startOn: la radio de un analizador que empieza, frente a lo que ya esta en marcha
void starting() {
    const Connected both{true, 1}, rtl{true, 0};
    check(startOn(both, a58, {}) == Rtl, "empezar: con todo libre, el RTL");
    check(startOn(both, a58, {video}) == C5, "empezar con el video en marcha: al C5, el video sigue");
    check(startOn(rtl, a58, {video}) == Rtl, "solo RTL: el analisis se queda el RTL (el video para, como hoy)");
    check(startOn(both, a58, {keeping(a24, Rtl)}) == C5, "el de 2,4 mide con el RTL: el de 5,8 va al C5");
    check(startOn(both, a24, {keeping(a58, Rtl)}) == Rtl,
          "el de 2,4 solo puede con el RTL: se lo queda (el de 5,8 para, no cambia de radio)");
    check(startOn(both, a24, {keeping(a58, C5), video}) == Rtl, "el de 2,4 va antes que el video");
    check(startOn(both, preferring(a58, Prefer::Rtl8812bu), {video}) == Rtl, "forzado al RTL, aunque pare el video");
    check(startOn(rtl, preferring(a58, Prefer::Esp32c5), {}) == None, "forzado al C5 sin C5: no empieza");
    check(startOn(Connected{}, a58, {}) == None, "nada conectado: no empieza");
    check(startOn(Connected{false, 1}, a58, {video}) == C5, "solo C5 viendo video: el analisis se lo queda");
}

// La radio del video: la elegida si esta (o se esta abriendo); en Auto, el RTL (color, resolucion completa)
void videoRadio() {
    using S = RadioState;
    check(videoOn(S::Open, S::Open, Prefer::Auto) == Rtl, "video en Auto con los dos: el RTL");
    check(videoOn(S::Opening, S::Open, Prefer::Auto) == Rtl, "Auto: con el RTL abriendose, se le espera");
    check(videoOn(S::Closed, S::Open, Prefer::Auto) == C5, "Auto: sin el RTL abierto, el C5");
    check(videoOn(S::Closed, S::Opening, Prefer::Auto) == C5, "Auto: el RTL no abre y el C5 se abre: el C5");
    check(videoOn(S::Open, S::Open, Prefer::Esp32c5) == C5, "forzado al C5: el C5");
    check(videoOn(S::Open, S::Opening, Prefer::Esp32c5) == C5, "forzado al C5 abriendose: se le espera");
    check(videoOn(S::Open, S::Closed, Prefer::Esp32c5) == Rtl, "forzado al C5 sin C5: el RTL");
    check(videoOn(S::Closed, S::Open, Prefer::Rtl8812bu) == C5, "forzado al RTL sin RTL: el C5");
    check(videoOn(S::Closed, S::Closed, Prefer::Auto) == Rtl, "nada abierto: el RTL");
    check(videoOn(S::None, S::Closed, Prefer::Auto) == C5, "sin RTL (la web): el C5");
    check(videoOn(S::Closed, S::None, Prefer::Esp32c5) == Rtl, "sin C5 (la demo): el RTL");
    const Connected both{true, 1};
    check(startOn(both, a58, {keeping(video, C5)}) == Rtl, "viendo video con el C5: el analisis, con el RTL");
}

// Varias placas C5: cada tarea con una distinta; la suya mientras siga, y si no hay libre, una ocupada (lo que la
// usaba se para, como en startOn)
void boards() {
    const Board up{true, false}, busy{true, true}, down{false, false};
    check(pickBoard({up, up}, -1) == 0, "varias C5: la primera libre");
    check(pickBoard({busy, up}, -1) == 1, "varias C5: la ocupada no, la otra");
    check(pickBoard({up, up}, 1) == 1, "varias C5: sigue con la suya");
    check(pickBoard({up, busy}, 1) == 0, "varias C5: la suya la usa otro: otra libre");
    check(pickBoard({up, down}, 1) == 0, "varias C5: la suya se desenchufa: otra");
    check(pickBoard({down, busy}, -1) == 1, "varias C5: sin libre, la ocupada");
    check(pickBoard({down, down}, 0) == -1 && pickBoard({}, -1) == -1, "varias C5: ninguna arriba");
}
}  // namespace

int main() {
    onlyRtl();
    rtlAndC5();
    onlyC5();
    tasks();
    keep();
    prefer();
    shots();
    starting();
    videoRadio();
    boards();
    std::printf("%s\n", failures ? "HAY FALLOS" : "todo ok");
    return failures ? 1 : 0;
}
