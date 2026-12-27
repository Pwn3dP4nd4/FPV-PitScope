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
    // fuera lo que acabo (empezo la siguiente) hace mas de kKeepMs
    while (rows_.size() > 1 && nowMs - rows_[rows_.size() - 2].tMs > kKeepMs) rows_.pop_back();
}

std::vector<float> History::grid(int firstMhz, int cells, int slices, qint64 sliceMs, qint64 nowMs) const {
    if (cells <= 0 || slices <= 0) return {};
    std::vector<float> out(size_t(cells) * size_t(slices), kNothing);
    const qint64 newest = nowMs / sliceMs;
    qint64 end = nowMs + 1;  // donde acaba la pasada: donde empieza la siguiente
    for (const Row &row : rows_) {
        const qint64 from = std::max<qint64>(0, newest - (std::max(end - 1, row.tMs)) / sliceMs);
        const qint64 to = std::min<qint64>(slices - 1, newest - row.tMs / sliceMs);
        if (from >= slices) break;
        end = row.tMs;
        for (auto it = row.db.lower_bound(firstMhz); it != row.db.end() && it->first < firstMhz + cells; ++it)
            for (qint64 s = from; s <= to; s++) {
                float &cell = out[size_t(s) * size_t(cells) + size_t(it->first - firstMhz)];
                cell = std::max(cell, it->second);
            }
    }
    return out;
}

}  // namespace waterfall
