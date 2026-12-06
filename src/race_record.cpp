#include "race_record.h"

#include <algorithm>

namespace racerec {

QString raceTime(double s) {
    const int t = std::max(0, static_cast<int>(s));
    const QLatin1Char zero('0');
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg(t / 60 % 60, 2, 10, zero).arg(t % 60, 2, 10, zero)
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, zero);
}

QString detailWithStats(const Event &e) {
    if (e.stats.isEmpty()) return e.detail;
    return e.detail.isEmpty() ? e.stats : e.detail + QLatin1Char(' ') + e.stats;
}

QVector<Gap> dropouts(const Pilot &p, const QVector<double> &movesS) {
    QVector<Gap> out;
    bool seen = false, inGap = false;
    double lastS = 0;  // la ultima vez que se le midio (o, sin medida, que se le vio)
    for (const Sample &x : p.samples) {
        if (!x.seen) {
            inGap = seen;
            continue;
        }
        if (inGap) {
            const auto between = [&](double m) { return m > lastS && m <= x.raceS; };
            const auto movedBefore = [&](double m) { return m <= lastS; };
            if (std::none_of(movesS.begin(), movesS.end(), between))
                out.push_back({lastS, x.raceS, int(std::count_if(movesS.begin(), movesS.end(), movedBefore))});
            inGap = false;
        }
        if (x.measured || !seen) lastS = x.raceS;
        seen = true;
    }
    return out;
}

Cat category(Ev k) {
    switch (k) {
    case Ev::Problem: return Cat::Serious;
    case Ev::Warn:
    case Ev::Shot:
    case Ev::Lost: return Cat::Warning;
    case Ev::Move:  // para la carrera siguiente: un cambio de canal a hacer, no un problema (ese es Problem)
    case Ev::Applied: return Cat::Change;
    case Ev::Info:
    case Ev::Start:
    case Ev::Ok:
    case Ev::Summary: break;
    }
    return Cat::Info;
}

QVector<Row> rows(const QVector<Race> &races, const QVector<Event> &events, int race) {
    // cuenta por piloto (carrera, indice) de cada categoria
    QVector<Row> rows;
    const auto rowOf = [&](int no, int pilot) -> Row & {
        for (Row &r : rows)
            if (r.race == no && r.pilot == pilot) return r;
        Row r;
        r.race = no;
        r.pilot = pilot;
        for (const Race &rr : races)
            if (rr.no == no && pilot >= 0 && pilot < rr.pilots.size()) r.rec = &rr.pilots[pilot];
        rows.push_back(r);
        return rows.back();
    };
    for (const Race &r : races)
        if (race == 0 || r.no == race)
            for (int i = 0; i < r.pilots.size(); i++) rowOf(r.no, i);
    for (const Event &e : events)
        if (e.race > 0 && (race == 0 || e.race == race))
            rowOf(e.race, e.pilot).n[static_cast<int>(category(e.kind))]++;
    // primero los que han tenido problemas, del peor video al mejor (la calidad ya cuenta la interferencia y los
    // cortes; cuantos eventos haya depende de cuanto cambie el aviso, no de lo mal que vaya: medido, R1 con 5 avisos
    // y 25 dB salia antes que R6 con 1 grave y 4 dB); los no vistos detras (medido: casi siempre es que ese piloto no
    // ha volado esa carrera); lo de toda la carrera al final
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if ((a.pilot < 0) != (b.pilot < 0)) return b.pilot < 0;
        if ((a.score() > 0) != (b.score() > 0)) return a.score() > 0;
        const float qa = a.rec && a.rec->health.seen > 0 ? a.rec->health.quality : 1e9f;
        const float qb = b.rec && b.rec->health.seen > 0 ? b.rec->health.quality : 1e9f;
        if (qa != qb) return qa < qb;
        if (a.score() != b.score()) return a.score() > b.score();
        return a.race != b.race ? a.race > b.race : a.pilot < b.pilot;
    });
    return rows;
}

}  // namespace racerec
