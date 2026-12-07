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
        p.lastDb = db;
        out << p;
    }
    return out;
}

QVector<SpectrumPoint> operator+(QVector<SpectrumPoint> a, const QVector<SpectrumPoint> &b) {
    a += b;
    return a;
}

float at(const waterfall::History &h, size_t row, int mhz) {
    const auto &r = h.rows().at(row).db;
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
    // un MHz con dos niveles: la media de potencia, no de dB
    {
        waterfall::History h;
        QVector<SpectrumPoint> b = bins(5700, 5701, 1, 0);
        for (int i = 0; i < b.size(); i++) b[i].lastDb = i < b.size() / 2 ? 0.f : 10.f * std::log10(19.f);
        h.add(b, 0, 0);
        check(std::fabs(at(h, 0, 5700) - 10) < 0.01f, "un MHz: media de potencia de sus bins (1 y 19 -> 10 dB)");
    }
    // como mucho kRows filas: se olvidan las mas viejas
    {
        waterfall::History h;
        for (int s = 0; s < waterfall::kRows + 10; s++) h.add(bins(5700, 5710, quint32(s + 1), float(s)), s, s);
        check(int(h.rows().size()) == waterfall::kRows && h.rows().back().sweep == 10, "como mucho kRows filas");
        h.clear();
        check(h.rows().empty(), "clear: vacia");
        h.add(bins(5700, 5710, 1, 2), 0, 0);
        check(h.rows().size() == 1, "tras clear, los seq de antes no cuentan");
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
