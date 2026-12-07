#include "waterfall.h"

#include <cmath>

namespace waterfall {

void History::clear() {
    rows_.clear();
    seq_.clear();
}

void History::openRow(int sweeps, qint64 nowMs) {
    rows_.push_front(Row{sweeps, nowMs, {}});
    if (int(rows_.size()) > kRows) rows_.pop_back();
}

void History::add(const QVector<SpectrumPoint> &bins, int sweeps, qint64 nowMs) {
    // de 156 kHz a 1 MHz, como la grafica: media de potencia y el seq mas reciente
    struct Cell {
        double lin = 0;
        int n = 0;
        quint32 seq = 0;
    };
    std::map<int, Cell> cells;
    for (const auto &b : bins) {
        if (b.seq == 0) continue;
        Cell &c = cells[int(std::floor(b.mhz))];
        c.lin += std::pow(10.0, b.lastDb / 10.0);
        c.n++;
        c.seq = std::max(c.seq, b.seq);
    }
    bool opened = false;
    for (const auto &[mhz, c] : cells) {
        auto seen = seq_.find(mhz);
        if (seen != seq_.end() && seen->second == c.seq) continue;  // no se ha vuelto a medir
        seq_[mhz] = c.seq;
        const float db = float(10 * std::log10(c.lin / c.n));
        if (rows_.empty()) openRow(sweeps, nowMs);
        if (rows_.front().db.count(mhz)) {
            // ya medido en esta fila: otra pasada si ha empezado otro barrido; si no, el mismo paso otra vez
            if (sweeps > rows_.front().sweep) {
                openRow(sweeps, nowMs);
                opened = true;
            }
        } else if (opened && rows_.size() > 1 && !rows_[1].db.count(mhz)) {
            rows_[1].db[mhz] = db;  // el final del barrido anterior, llegado con el principio de este
            continue;
        }
        rows_.front().db[mhz] = db;
    }
}

}  // namespace waterfall
