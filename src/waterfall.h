#pragma once
// Cascada del analizador de 5,8 GHz (src/waterfall_view.h): lo que midio cada pasada del barrido, una fila por
// pasada, para ver lo que la grafica de espectro resume en una curva: cuando se encendio un VTX, si se desplaza al
// calentarse, el ritmo de un WiFi. Sin Qt Widgets.
#include <QVector>
#include <QtGlobal>

#include <deque>
#include <map>

#include "backend.h"  // SpectrumPoint

namespace waterfall {

// ~6 min con el barrido de toda la banda (~3 s por pasada)
inline constexpr int kRows = 120;

struct Row {
    int sweep = 0;           // SurveyData::sweeps al empezarla
    qint64 tMs = 0;          // cuando empezo (el reloj de quien llama a History::add)
    std::map<int, float> db;  // por MHz (floor(mhz)): el pico de esa pasada (SpectrumPoint::lastPeakDb), dB
};

class History {
public:
    void clear();
    // Una actualizacion del espectro (bins de 156 kHz, SurveyData::bins), con los barridos completos hasta ahora y la
    // hora. Cada MHz recien medido (SpectrumPoint::seq ha cambiado) va a la fila en curso; uno que ya estaba en ella
    // abre otra si ha empezado otro barrido (si no, es el mismo paso medido otra vez y la sustituye). El final del
    // barrido anterior que llega con el contador ya avanzado completa su fila, no la nueva.
    void add(const QVector<SpectrumPoint> &bins, int sweeps, qint64 nowMs);
    const std::deque<Row> &rows() const { return rows_; }  // la mas reciente primero; como mucho kRows

private:
    void openRow(int sweeps, qint64 nowMs);
    std::deque<Row> rows_;
    std::map<int, quint32> seq_;  // por MHz, el ultimo seq visto
};

}  // namespace waterfall
