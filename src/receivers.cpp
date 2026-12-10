#include "receivers.h"

#include <algorithm>

namespace receivers {
namespace {

// Las radios que puede usar una peticion, de mejor a peor (sin None)
std::vector<Receiver> candidates(const Connected &c, const Request &r) {
    const auto has = [&c](Receiver x) { return x == Receiver::Rtl8812bu ? c.rtl8812bu : c.esp32c5 > 0; };
    if (r.keep != Receiver::None && has(r.keep)) return {r.keep};
    std::vector<Receiver> want;
    // el video, con el RTL8812BU si lo hay (aunque este ocupado: la ventana ve el video de una sola radio); si no,
    // un C5
    if (r.task == Task::Video) want = {c.rtl8812bu ? Receiver::Rtl8812bu : Receiver::Esp32c5};
    else if (r.prefer == Prefer::Rtl8812bu) want = {Receiver::Rtl8812bu};
    else if (r.prefer == Prefer::Esp32c5) want = {Receiver::Esp32c5};
    else want = {Receiver::Rtl8812bu, Receiver::Esp32c5};
    std::erase_if(want, [&](Receiver x) { return !has(x) || !canDo(x, r.task); });
    return want;
}

// Como de bueno es un reparto, para comparar: primero que se atienda lo que va antes en la lista, luego que cada
// peticion (en orden) tenga su radio preferida. Menor es mejor.
struct Score {
    std::vector<int> unserved, rank;
    bool operator<(const Score &o) const { return unserved != o.unserved ? unserved < o.unserved : rank < o.rank; }
};

// Busca entre todos los repartos posibles (son pocos: tres tareas, unas pocas radios)
struct Search {
    std::vector<std::vector<Receiver>> options;  // por peticion
    std::vector<bool> fixed;                     // por peticion: keep (no puede quedarse sin radio)
    bool rtlFree = false;
    int c5Free = 0;
    std::vector<Receiver> cur, best;
    Score score, bestScore;

    bool take(Receiver x) {
        if (x == Receiver::Rtl8812bu) return rtlFree ? (rtlFree = false, true) : false;
        return c5Free > 0 ? (--c5Free, true) : false;
    }
    void give(Receiver x) {
        if (x == Receiver::Rtl8812bu) rtlFree = true;
        else ++c5Free;
    }
    void next(size_t i, Receiver x, int unserved, int rank) {
        cur[i] = x;
        score.unserved.push_back(unserved);
        score.rank.push_back(rank);
        run(i + 1);
        score.unserved.pop_back();
        score.rank.pop_back();
    }
    void run(size_t i) {
        if (i == options.size()) {
            if (best.empty() || score < bestScore) best = cur, bestScore = score;
            return;
        }
        for (size_t k = 0; k < options[i].size(); ++k) {
            if (!take(options[i][k])) continue;
            next(i, options[i][k], 0, static_cast<int>(k));
            give(options[i][k]);
        }
        if (!fixed[i]) next(i, Receiver::None, 1, 0);
    }
};

}  // namespace

Receiver videoOn(RadioState rtl, RadioState c5, Prefer prefer) {
    const auto up = [](RadioState s) { return s == RadioState::Open || s == RadioState::Opening; };
    if (prefer == Prefer::Esp32c5 && up(c5)) return Receiver::Esp32c5;
    if (prefer == Prefer::Rtl8812bu && up(rtl)) return Receiver::Rtl8812bu;
    if (up(rtl)) return Receiver::Rtl8812bu;
    if (up(c5)) return Receiver::Esp32c5;
    return rtl == RadioState::None ? Receiver::Esp32c5 : Receiver::Rtl8812bu;
}

int pickBoard(const std::vector<Board> &boards, int keep) {
    const int n = static_cast<int>(boards.size());
    if (keep >= 0 && keep < n && boards[keep].up && !boards[keep].busy) return keep;
    for (int i = 0; i < n; ++i)
        if (boards[i].up && !boards[i].busy) return i;
    for (int i = 0; i < n; ++i)
        if (boards[i].up) return i;
    return -1;
}

bool canDo(Receiver r, Task t) {
    if (r == Receiver::Rtl8812bu) return true;
    return r == Receiver::Esp32c5 && t != Task::Analyzer24;
}

Plan assign(const Connected &connected, const std::vector<Request> &requests, int pinned) {
    Search s;
    s.rtlFree = connected.rtl8812bu;
    s.c5Free = connected.esp32c5;
    for (size_t i = 0; i < requests.size(); ++i) {
        s.options.push_back(candidates(connected, requests[i]));
        s.fixed.push_back(requests[i].keep != Receiver::None && !s.options[i].empty());
    }
    s.cur.assign(requests.size(), Receiver::None);
    s.run(0);
    Plan p;
    p.receivers = s.best;
    const int usedC5 = static_cast<int>(std::count(p.receivers.begin(), p.receivers.end(), Receiver::Esp32c5));
    p.shotC5 = std::clamp(std::min(connected.esp32c5 - usedC5, pinned), 0, connected.esp32c5);
    return p;
}

Receiver startOn(const Connected &connected, const Request &start, const std::vector<Request> &running) {
    std::vector<Request> all{start};
    all.insert(all.end(), running.begin(), running.end());
    const Receiver r = assign(connected, all, 0).receivers.front();
    // assign no quita la radio a lo que ya mide (keep): si asi no cabe, el que empieza gana (como con un solo
    // adaptador) y lo que la usaba se para
    return r != Receiver::None ? r : assign(connected, {start}, 0).receivers.front();
}

}  // namespace receivers
