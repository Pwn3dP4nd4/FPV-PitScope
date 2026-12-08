#include "waterfall.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace waterfall {

void History::clear() {
    rows_.clear();
    seq_.clear();
    lastMhz_ = 0;
}

void History::openRow(int sweeps, qint64 nowMs) {
    rows_.push_front(Row{sweeps, nowMs, {}});
    if (int(rows_.size()) > kRows) rows_.pop_back();
}

void History::add(const QVector<SpectrumPoint> &bins, int sweeps, qint64 nowMs) {
    // de 156 kHz a 1 MHz, como la grafica: el pico mas alto y el seq mas reciente
    struct Cell {
        int mhz = 0;
        float db = -100;
        quint32 seq = 0;
    };
    std::map<int, Cell> cells;
    for (const auto &b : bins) {
        if (b.seq == 0) continue;
        const int mhz = int(std::floor(b.mhz));
        Cell &c = cells[mhz];
        c.mhz = mhz;
        c.db = std::max(c.db, b.lastPeakDb);
        c.seq = std::max(c.seq, b.seq);
    }
    // lo recien medido, en el orden en que se midio (el barrido va de abajo arriba: seq y luego MHz)
    std::vector<Cell> fresh;
    for (const auto &[mhz, c] : cells) {
        auto seen = seq_.find(mhz);
        if (seen != seq_.end() && seen->second == c.seq) continue;  // no se ha vuelto a medir
        seq_[mhz] = c.seq;
        fresh.push_back(c);
    }
    std::stable_sort(fresh.begin(), fresh.end(), [](const Cell &a, const Cell &b) { return a.seq < b.seq; });
    for (const Cell &c : fresh) {
        // otra pasada: el barrido ha vuelto abajo (un MHz no por encima del ultimo medido) con el contador ya
        // avanzado. Lo que llega con el contador avanzado sin volver abajo es el final del barrido anterior; un MHz
        // que vuelve abajo sin avanzar el contador es el mismo paso medido otra vez (lo sustituye)
        if (rows_.empty() || (sweeps > rows_.front().sweep && c.mhz <= lastMhz_)) openRow(sweeps, nowMs);
        rows_.front().db[c.mhz] = c.db;
        lastMhz_ = c.mhz;
    }
}

}  // namespace waterfall
