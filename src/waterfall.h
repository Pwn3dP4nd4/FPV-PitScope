#pragma once
// Cascada del analizador de 5,8 GHz (src/waterfall_view.h): lo que midio cada pasada del barrido, una fila por
// pasada, para ver lo que la grafica de espectro resume en una curva: cuando se encendio un VTX, si se desplaza al
// calentarse, el ritmo de un WiFi. Por tiempo, no por filas: un barrido dura de ~1,4 a ~4 s, segun el receptor y los
// pilotos que comprueba (medido). Sin Qt Widgets.
#include <QVector>
#include <QtGlobal>

#include <deque>
#include <map>
#include <vector>

#include "backend.h"  // SpectrumPoint

namespace waterfall {

inline constexpr qint64 kKeepMs = 6 * 60 * 1000;  // lo que se guarda
inline constexpr float kNothing = -1000;           // History::grid: ahi no se midio nada

struct Row {
    int sweep = 0;           // SurveyData::sweeps al empezarla
    qint64 tMs = 0;          // cuando empezo (el reloj de quien llama a History::add)
    std::map<int, float> db;  // por MHz (floor(mhz)): el pico de esa pasada (SpectrumPoint::lastPeakDb), dB
};

class History {
public:
    void clear();
    // Una actualizacion del espectro (bins de 156 kHz, SurveyData::bins), con los barridos completos hasta ahora y la
    // hora. Cada MHz recien medido (SpectrumPoint::seq ha cambiado) va a la fila en curso; en el orden en que se
    // midio, uno que no esta por encima del anterior abre otra si ha empezado otro barrido (si no, es el mismo paso
    // medido otra vez y la sustituye). El final del barrido anterior que llega con el contador ya avanzado completa
    // su fila, no la nueva; el principio del siguiente va a una nueva aunque la cascada empezara a mitad de barrido.
    void add(const QVector<SpectrumPoint> &bins, int sweeps, qint64 nowMs);
    const std::deque<Row> &rows() const { return rows_; }  // la mas reciente primero; kKeepMs
    // Para pintarla: slices trozos de sliceMs, el que contiene nowMs primero, y en cada uno cells MHz desde firstMhz
    // (seguidos, trozo a trozo). Cada pasada ocupa desde que empezo hasta la siguiente (la ultima, hasta nowMs); con
    // varias en un trozo, la mas fuerte: ninguna se pierde. Los trozos van con el reloj (multiplos de sliceMs), no con
    // nowMs: al avanzar bajan enteros, sin cambiar lo que hay en cada uno
    std::vector<float> grid(int firstMhz, int cells, int slices, qint64 sliceMs, qint64 nowMs) const;

private:
    void openRow(int sweeps, qint64 nowMs);
    std::deque<Row> rows_;
    std::map<int, quint32> seq_;  // por MHz, el ultimo seq visto
    int lastMhz_ = 0;              // el ultimo MHz apuntado: si el siguiente no esta por encima, el barrido ha vuelto
};

}  // namespace waterfall
