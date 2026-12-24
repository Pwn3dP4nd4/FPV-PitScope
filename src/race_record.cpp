#include "race_record.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QIODevice>

#include <algorithm>
#include <utility>

namespace racerec {

// ---- pack / unpack: QDataStream, comprimido. Lo guarda la propia app: si algo no cuadra, no se recupera nada.
// Los operadores, aqui (no en un espacio anonimo): QList los busca en el espacio de nombres de lo que guarda ----
constexpr quint32 kMagic = 0x50534833;  // "PSH3": cambiarlo si cambia lo que se guarda (lo de antes no se recupera)

template <class E>
static void putEnum(QDataStream &d, E v) { d << qint32(v); }
// last: el ultimo valor de E; otro es que lo guardado esta danado (unpack no lo recupera)
template <class E>
static void getEnum(QDataStream &d, E &v, E last) {
    qint32 x = 0;
    d >> x;
    if (x < 0 || x > qint32(last)) return d.setStatus(QDataStream::ReadCorruptData);
    v = static_cast<E>(x);
}

static QDataStream &operator<<(QDataStream &d, const advisor::Candidate &c) {
    return d << QString::fromStdString(c.name) << c.mhz << c.hdzero << c.bw_mhz;
}
static QDataStream &operator>>(QDataStream &d, advisor::Candidate &c) {
    QString name;
    d >> name >> c.mhz >> c.hdzero >> c.bw_mhz;
    c.name = name.toStdString();
    return d;
}

static QDataStream &operator<<(QDataStream &d, const race::ChannelHealth &h) {
    d << h.ch << h.sweeps << h.seen << h.lost << h.snr_med << h.snr_low << h.intruders << h.channel_cost
      << h.penalty << h.quality;
    putEnum(d, h.now);
    return d << h.now_db << h.now_seen << h.now_snr << h.drifted << h.drift_mhz;
}
static QDataStream &operator>>(QDataStream &d, race::ChannelHealth &h) {
    d >> h.ch >> h.sweeps >> h.seen >> h.lost >> h.snr_med >> h.snr_low >> h.intruders >> h.channel_cost
      >> h.penalty >> h.quality;
    getEnum(d, h.now, race::Look::Good);
    return d >> h.now_db >> h.now_seen >> h.now_snr >> h.drifted >> h.drift_mhz;
}

static QDataStream &operator<<(QDataStream &d, const Sample &x) {
    return d << x.raceS << x.seen << x.measured << x.snr << x.intruder;
}
static QDataStream &operator>>(QDataStream &d, Sample &x) {
    return d >> x.raceS >> x.seen >> x.measured >> x.snr >> x.intruder;
}

static QDataStream &operator<<(QDataStream &d, const Pilot &p) {
    return d << p.pilotId << p.name << p.channels << p.health << p.samples;
}
static QDataStream &operator>>(QDataStream &d, Pilot &p) {
    return d >> p.pilotId >> p.name >> p.channels >> p.health >> p.samples;
}

static QDataStream &operator<<(QDataStream &d, const Race &r) { return d << r.no << r.start << r.end << r.pilots; }
static QDataStream &operator>>(QDataStream &d, Race &r) { return d >> r.no >> r.start >> r.end >> r.pilots; }

static QDataStream &operator<<(QDataStream &d, const Event &e) {
    d << e.when << e.raceS << e.sweep;
    putEnum(d, e.kind);
    return d << e.channel << e.what << e.detail << e.to << e.stats << e.race << e.pilot << e.episode << e.jpeg
             << e.thumb << e.fromS;
}
static QDataStream &operator>>(QDataStream &d, Event &e) {
    d >> e.when >> e.raceS >> e.sweep;
    getEnum(d, e.kind, Ev::Lost);
    return d >> e.channel >> e.what >> e.detail >> e.to >> e.stats >> e.race >> e.pilot >> e.episode >> e.jpeg
           >> e.thumb >> e.fromS;
}

static QDataStream &operator<<(QDataStream &d, const Episode &e) {
    return d << e.race << e.pilot << e.episode << e.start << e.end << e.startS << e.endS;
}
static QDataStream &operator>>(QDataStream &d, Episode &e) {
    return d >> e.race >> e.pilot >> e.episode >> e.start >> e.end >> e.startS >> e.endS;
}

QByteArray pack(const Session &s) {
    QByteArray raw;
    QDataStream d(&raw, QIODevice::WriteOnly);
    d.setVersion(QDataStream::Qt_6_0);
    d << kMagic << s.events << s.races << s.episodes;
    return qCompress(raw);
}

std::optional<Session> unpack(const QByteArray &data) {
    const QByteArray raw = qUncompress(data);
    if (raw.isEmpty()) return std::nullopt;
    QDataStream d(raw);
    d.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    d >> magic;
    if (magic != kMagic) return std::nullopt;
    Session s;
    d >> s.events >> s.races >> s.episodes;
    if (d.status() != QDataStream::Ok || !d.atEnd()) return std::nullopt;
    return s;
}

QString pilotName(const Pilot &p, int index) {
    // el texto, el del informe (el mismo en el Historial)
    return p.name.isEmpty() ? QCoreApplication::translate("RaceReport", "Pilot %1").arg(index + 1) : p.name;
}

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

LapVideo lapVideo(const Pilot &p, const Lap &lap, const QVector<Gap> &gaps) {
    const double from = lap.atS - lap.timeS;
    LapVideo v;
    QVector<float> snr;
    int good = 0;
    for (const Sample &x : p.samples) {
        if (x.raceS <= from || x.raceS > lap.atS || !x.seen || !x.measured) continue;
        snr << x.snr;
        good += goodVideo(x);
        v.intruder = v.intruder || x.intruder;
    }
    for (const Gap &g : gaps) v.unseenS += std::max(0.0, std::min(g.toS, lap.atS) - std::max(g.fromS, from));
    v.measured = int(snr.size());
    if (snr.isEmpty()) return v;
    std::sort(snr.begin(), snr.end());
    v.snrLow = snr.front();
    v.snrMed = snr[snr.size() / 2];
    v.goodPercent = qRound(100.0 * good / v.measured);
    return v;
}

LapPicks pickLaps(const QVector<Lap> &laps, const QVector<LapVideo> &video) {
    LapPicks out;
    int timed = 0, rated = 0;
    for (int i = 0; i < laps.size(); i++) {
        if (laps[i].number > 0) {
            timed++;
            if (out.best < 0 || laps[i].timeS < laps[out.best].timeS) out.best = i;
        }
        if (!video[i].rated()) continue;
        rated++;
        const auto how = [&](int k) { return std::pair(video[k].goodPercent, video[k].snrMed); };
        if (out.worst < 0 || how(i) < how(out.worst)) out.worst = i;
    }
    if (timed < 2) out.best = -1;
    if (rated < 2 || video[out.worst].goodPercent == 100) out.worst = -1;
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
