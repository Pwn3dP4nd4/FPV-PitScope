// Aviso de sintonia desplazada (src/tuning_hint.h), sin ventana ni adaptador: cuando sale, donde dice que esta el VTX
// y cuando se va. Las medidas son las de un estudio con senales sinteticas, una grabacion y el log de un usuario.
//   tuning_hint_test        todos los casos; sale con 1 si alguno falla
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include "tuning_hint.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-76s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

constexpr qint64 kStep = 250;  // ms entre lecturas, como las del backend

// Lecturas seguidas viendo un canal, como llegan a la ventana
struct Feed {
    tuning::Hint hint;
    qint64 t = 1000;
    double watch = 5800;
    std::optional<double> vtx;  // lo que dice la ultima lectura

    void one(std::optional<double> off) {
        t += kStep;
        vtx = hint.update({t, watch, off});
    }
    // off durante s segundos desde la primera lectura (esa incluida)
    void hold(double s, std::optional<double> off) {
        for (qint64 k = 0; k <= qint64(s * 1000) / kStep; k++) one(off);
    }
};

bool near(const std::optional<double> &v, double mhz) { return v && std::fabs(*v - mhz) < 0.01; }

void whenItShows() {
    Feed f;
    f.hold(4.75, 5.5);
    check(!f.vtx, "5,5 MHz de mas, menos de 5 s: nada");
    f.one(5.5);
    check(near(f.vtx, 5805.5), "a los 5 s: el VTX, en 5805,5 MHz");

    Feed below;
    below.hold(5, -4);
    check(near(below.vtx, 5796), "tambien por debajo");

    Feed mean;
    for (int k = 0; k <= 20; k++) mean.one(k % 2 ? 4.0 : 5.0);
    check(mean.vtx && std::fabs(*mean.vtx - 5804.5) < 0.1, "el VTX, donde dice la media de las lecturas");
}

void wellTuned() {
    // bien sintonizado: de -0,6 a +1,6 MHz (14 escaneos con video de 4 canales y una grabacion)
    for (double off : {-0.6, 0.0, 1.6, 2.9, -2.9}) {
        Feed f;
        f.hold(20, off);
        check(!f.vtx, "bien sintonizado, " + std::to_string(off).substr(0, 4) + " MHz: nada");
    }
    // una luz que parpadea mueve los niveles de algunos VTX hasta 5 MHz: a veces se lee desplazado
    Feed jumps;
    bool shown = false;
    for (int k = 0; k < 80; k++) {
        jumps.one(k % 3 ? -5.0 : 0.0);
        shown = shown || jumps.vtx;
    }
    check(!shown, "niveles que saltan con la imagen: nada");
    Feed sides;
    for (int k = 0; k < 80; k++) {
        sides.one(k % 16 < 8 ? 4.0 : -4.0);
        shown = shown || sides.vtx;
    }
    check(!shown, "desplazado a un lado y al otro: nada");
}

void startsOver() {
    Feed unlocked;
    unlocked.hold(4, 5.5);
    unlocked.one(std::nullopt);
    unlocked.hold(4.75, 5.5);
    check(!unlocked.vtx, "una lectura sin enganche: los 5 s empiezan otra vez");
    unlocked.one(5.5);
    check(unlocked.vtx.has_value(), "y cuentan desde que vuelve a enganchar");

    Feed stalled;
    stalled.hold(4, 5.5);
    stalled.t += 3000;  // sin lecturas: lo de en medio no se sabe
    stalled.hold(4.75, 5.5);
    check(!stalled.vtx, "3 s sin lecturas no cuentan como seguidos");

    Feed other;
    other.hold(4, 5.5);
    other.watch = 5740;
    other.hold(4.75, 5.5);
    check(!other.vtx, "otro canal: los 5 s empiezan otra vez");
}

void whenItGoes() {
    Feed f;
    f.hold(5, 3.1);
    for (double off : {2.9, 3.2, 2.6}) f.one(off);
    check(f.vtx.has_value(), "puesto, no parpadea alrededor de 3 MHz");
    f.one(2.4);
    check(!f.vtx, "se va por debajo de 2,5 MHz");

    Feed lost;
    lost.hold(6, 5.5);
    lost.one(std::nullopt);
    check(!lost.vtx, "se va al perder la imagen");

    Feed tuned;
    tuned.hold(6, 5.5);
    tuned.watch = 5805.5;
    tuned.one(5.5);  // la primera lectura tras sintonizar aun puede ser del canal de antes
    check(!tuned.vtx, "se va al sintonizar otra frecuencia");
    tuned.hold(10, 0.1);
    check(!tuned.vtx, "y bien sintonizado no vuelve");
}

void ignored() {
    Feed f;
    f.hold(6, 5.5);
    f.hint.ignore();
    f.one(5.5);
    f.hint.ignore();  // otra vez no lo deshace
    f.hold(10, 5.5);
    check(!f.vtx, "ignorado: no vuelve en ese canal");
    f.one(std::nullopt);
    f.hold(10, 5.5);
    check(!f.vtx, "ignorado: tampoco al perder la imagen y recuperarla");
    f.watch = 5740;
    f.hold(5, 5.5);
    check(near(f.vtx, 5745.5), "en otro canal si");

    Feed early;
    early.hold(2, 5.5);
    early.hint.ignore();  // sin aviso no hay nada que ignorar
    early.hold(5, 5.5);
    check(early.vtx.has_value(), "ignorar sin aviso no hace nada");
}
}  // namespace

int main() {
    whenItShows();
    wellTuned();
    startsOver();
    whenItGoes();
    ignored();
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
