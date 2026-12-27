// Filas de la cascada del analizador (src/waterfall.h): una por pasada del barrido, sin adaptador.
//   waterfall_test        sale con 1 si algun caso falla
#include <cmath>
#include <cstdio>

#include "waterfall.h"

namespace {
int failures = 0;

void check(bool ok, const char *what) {
    std::printf("%-64s %s\n", what, ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// bins de 156 kHz de lo a hi MHz, medidos en el paso seq, con db en la ultima pasada
QVector<SpectrumPoint> bins(double lo, double hi, quint32 seq, float db) {
    QVector<SpectrumPoint> out;
    for (double f = lo + 0.078; f < hi; f += 0.15625) {
        SpectrumPoint p{f, 0, 0, 0, seq};
        p.lastPeakDb = db;
        out << p;
    }
    return out;
}

QVector<SpectrumPoint> operator+(QVector<SpectrumPoint> a, const QVector<SpectrumPoint> &b) {
    a += b;
    return a;
}

float at(const waterfall::History &h, size_t row, int mhz) {
    if (row >= h.rows().size()) return NAN;
    const auto &r = h.rows()[row].db;
    const auto it = r.find(mhz);
    return it == r.end() ? NAN : it->second;
}
}  // namespace

int main() {
    // un barrido en tres actualizaciones (por tercios, como el backend cada segundo): una sola fila
    {
        waterfall::History h;
        h.add(bins(5700, 5710, 1, 2), 0, 0);
        h.add(bins(5700, 5710, 1, 2) + bins(5710, 5720, 2, 20), 0, 1000);
        h.add(bins(5700, 5710, 1, 2) + bins(5710, 5720, 2, 20) + bins(5720, 5730, 3, 3), 0, 2000);
        check(h.rows().size() == 1 && h.rows()[0].db.size() == 30, "un barrido por tercios: una fila de 30 MHz");
        check(std::fabs(at(h, 0, 5715) - 20) < 0.01f && std::fabs(at(h, 0, 5705) - 2) < 0.01f,
              "cada MHz con lo de su pasada");
        h.add(bins(5700, 5710, 1, 2) + bins(5710, 5720, 2, 20) + bins(5720, 5730, 3, 3), 0, 3000);
        check(h.rows().size() == 1, "sin nada recien medido (mismo seq): nada cambia");
    }
    // el barrido siguiente: otra fila, la mas reciente primero
    {
        waterfall::History h;
        h.add(bins(5700, 5730, 1, 2), 0, 0);
        h.add(bins(5700, 5730, 2, 15), 1, 3000);
        check(h.rows().size() == 2 && h.rows()[0].sweep == 1 && h.rows()[0].tMs == 3000,
              "otro barrido: otra fila, delante");
        check(std::fabs(at(h, 0, 5710) - 15) < 0.01f && std::fabs(at(h, 1, 5710) - 2) < 0.01f,
              "la nueva con lo nuevo, la anterior como estaba");
    }
    // el mismo paso medido otra vez (recortado, con 10 dB menos) sin cambiar de barrido: lo sustituye
    {
        waterfall::History h;
        h.add(bins(5700, 5720, 1, 30), 0, 0);
        h.add(bins(5700, 5720, 2, 28), 0, 500);
        check(h.rows().size() == 1 && std::fabs(at(h, 0, 5710) - 28) < 0.01f,
              "el mismo paso otra vez, mismo barrido: sustituye, no abre fila");
    }
    // el final de un barrido llega junto con el principio del siguiente (ya con el contador avanzado)
    {
        waterfall::History h;
        h.add(bins(5700, 5720, 1, 2), 0, 0);
        h.add(bins(5700, 5710, 3, 9) + bins(5710, 5720, 1, 2) + bins(5720, 5730, 2, 7), 1, 1000);
        check(h.rows().size() == 2, "fin de un barrido y principio del otro: dos filas");
        check(std::fabs(at(h, 1, 5725) - 7) < 0.01f && std::isnan(at(h, 0, 5725)),
              "el final del barrido anterior completa su fila, no la nueva");
        check(std::fabs(at(h, 0, 5705) - 9) < 0.01f && std::isnan(at(h, 0, 5715)),
              "el principio del nuevo, en la nueva");
    }
    // la cascada empieza a mitad de barrido (su primera fila no tiene el principio de la banda): el principio del
    // barrido siguiente va a una fila nueva, no a esa, aunque en ella no este ese MHz
    {
        waterfall::History h;
        h.add(bins(5700, 5720, 1, 2), 0, 0);
        h.add(bins(5700, 5720, 1, 2) + bins(5640, 5660, 2, 9), 1, 1000);
        check(h.rows().size() == 2 && h.rows()[0].sweep == 1, "empezada a medias: el barrido siguiente, otra fila");
        check(std::fabs(at(h, 0, 5650) - 9) < 0.01f && std::isnan(at(h, 1, 5650)),
              "el principio del barrido siguiente, en la nueva");
        h.add(bins(5700, 5720, 1, 2) + bins(5640, 5660, 2, 9) + bins(5660, 5680, 3, 4), 1, 2000);
        check(h.rows().size() == 2 && std::fabs(at(h, 0, 5670) - 4) < 0.01f, "y lo que sigue, en la misma");
    }
    // un MHz con una rafaga en uno solo de sus bins: el pico de la pasada es el de ese bin
    {
        waterfall::History h;
        QVector<SpectrumPoint> b = bins(5700, 5701, 1, 3);
        b[2].lastPeakDb = 22;
        h.add(b, 0, 0);
        check(std::fabs(at(h, 0, 5700) - 22) < 0.01f, "un MHz: el pico mas alto de sus bins");
    }
    // guarda kKeepMs, dure lo que dure cada barrido (con 120 filas, al barrer el doble de rapido guardaba la mitad)
    for (const qint64 sweepMs : {3000, 1500}) {
        waterfall::History h;
        const int sweeps = int(2 * waterfall::kKeepMs / sweepMs);
        for (int s = 0; s <= sweeps; s++) h.add(bins(5700, 5710, quint32(s + 1), 5), s, s * sweepMs);
        const qint64 kept = sweeps * sweepMs - h.rows().back().tMs;
        std::printf("  barridos de %.1f s: %d filas, %.0f s\n", double(sweepMs) / 1000, int(h.rows().size()),
                    double(kept) / 1000);
        check(kept >= waterfall::kKeepMs && kept <= waterfall::kKeepMs + sweepMs, "guarda 6 minutos, no unas filas");
    }
    // grid: cada barrido ocupa el tiempo que duro (el ultimo, hasta ahora), en trozos iguales, el mas reciente primero
    {
        waterfall::History h;
        h.add(bins(5700, 5702, 1, 2), 0, 0);      // 3 s
        h.add(bins(5700, 5702, 2, 25), 1, 3000);  // 1 s
        h.add(bins(5700, 5702, 3, 4), 2, 4000);   // hasta ahora, 5,5 s
        h.add(bins(5700, 5702, 3, 4), 2, 5500);
        const std::vector<float> g = h.grid(5700, 2, 8, 1000, 5500);
        const auto col = [&](int slice) { return g[size_t(slice) * 2]; };
        check(col(0) == 4 && col(1) == 4 && col(2) == 25 && col(3) == 2 && col(5) == 2,
              "grid: cada barrido, lo que duro");
        check(col(6) == waterfall::kNothing && col(7) == waterfall::kNothing, "grid: antes de empezar, nada");
        const std::vector<float> wide = h.grid(5700, 2, 2, 3000, 5500);
        check(wide[0] == 25 && wide[2] == 2, "grid: varios barridos en un trozo, el mas fuerte (ninguno se pierde)");
    }
    {
        waterfall::History h;
        h.add(bins(5700, 5710, 1, 2), 0, 0);
        h.clear();
        check(h.rows().empty(), "clear: vacia");
        h.add(bins(5700, 5710, 1, 2), 0, 0);
        check(h.rows().size() == 1, "tras clear, los seq de antes no cuentan");
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
