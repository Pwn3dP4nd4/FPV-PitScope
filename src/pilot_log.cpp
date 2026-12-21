#include "pilot_log.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSettings>

#include <algorithm>
#include <cmath>

namespace pilotlog {
namespace {

float median(QVector<float> v) {
    if (v.isEmpty()) return 0;
    std::sort(v.begin(), v.end());
    const int n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

Entry entryOf(const racerec::Pilot &p, const racerec::Row *counts, const QDateTime &when, const QString &heat) {
    const race::ChannelHealth &h = p.health;
    Entry e;
    e.pilotId = p.pilotId;
    e.when = when;
    e.heat = heat;
    e.channels = p.channels;
    e.sweeps = h.sweeps;
    e.seen = h.seen;
    e.snrMed = h.snr_med;
    e.snrLow = h.snr_low;
    e.quality = h.quality;
    e.lostPct = racerec::lostPercent(h);
    e.intruderPct = h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0;
    if (counts) {
        e.serious = counts->n[int(racerec::Cat::Serious)];
        e.warnings = counts->n[int(racerec::Cat::Warning)];
    }
    return e;
}

QJsonObject toObject(const Entry &e) {
    return QJsonObject{{"pilot", e.pilotId},
                       {"when", e.when.toString(Qt::ISODate)},
                       {"heat", e.heat},
                       {"channels", QJsonArray::fromStringList(e.channels)},
                       {"sweeps", e.sweeps},
                       {"seen", e.seen},
                       {"snrMed", e.snrMed},
                       {"snrLow", e.snrLow},
                       {"quality", e.quality},
                       {"lost", e.lostPct},
                       {"intruders", e.intruderPct},
                       {"serious", e.serious},
                       {"warnings", e.warnings}};
}

Entry fromObject(const QJsonObject &o) {
    Entry e;
    e.pilotId = o.value(QLatin1String("pilot")).toString();
    e.when = QDateTime::fromString(o.value(QLatin1String("when")).toString(), Qt::ISODate);
    e.heat = o.value(QLatin1String("heat")).toString();
    for (const QJsonValue &c : o.value(QLatin1String("channels")).toArray()) e.channels << c.toString();
    e.sweeps = o.value(QLatin1String("sweeps")).toInt();
    e.seen = o.value(QLatin1String("seen")).toInt();
    e.snrMed = float(o.value(QLatin1String("snrMed")).toDouble());
    e.snrLow = float(o.value(QLatin1String("snrLow")).toDouble());
    e.quality = float(o.value(QLatin1String("quality")).toDouble());
    e.lostPct = o.value(QLatin1String("lost")).toInt();
    e.intruderPct = o.value(QLatin1String("intruders")).toInt();
    e.serious = o.value(QLatin1String("serious")).toInt();
    e.warnings = o.value(QLatin1String("warnings")).toInt();
    return e;
}

}  // namespace

QVector<Entry> entriesOf(const racerec::Race &race, const QVector<racerec::Event> &events, const QString &heat) {
    QVector<Entry> out;
    if (!race.anySeen()) return out;
    const QVector<racerec::Race> one{race};
    const QVector<racerec::Row> rows = racerec::rows(one, events, race.no);
    for (int i = 0; i < race.pilots.size(); i++) {
        const racerec::Pilot &p = race.pilots[i];
        if (p.pilotId.isEmpty() || p.health.sweeps == 0) continue;
        const auto row = std::find_if(rows.cbegin(), rows.cend(), [i](const racerec::Row &r) { return r.pilot == i; });
        out.push_back(entryOf(p, row != rows.cend() ? &*row : nullptr, race.start, heat));
    }
    return out;
}

Summary summarize(const QVector<Entry> &mine) {
    Summary s;
    QVector<float> quality, snr;
    int lost = 0;
    QMap<QString, QVector<float>> byChannel;  // las calidades en las que se le vio
    QMap<QString, int> racesOn;
    for (const Entry &e : mine) {
        s.races++;
        s.serious += e.serious;
        s.warnings += e.warnings;
        const QString ch = e.channels.value(e.channels.size() - 1);
        racesOn[ch]++;
        byChannel[ch];  // aunque no se le viera, el canal sale
        if (e.neverSeen()) {
            s.unseen++;
            continue;
        }
        quality << e.quality;
        snr << e.snrMed;
        lost += e.lostPct;
        byChannel[ch] << e.quality;
    }
    s.quality = median(quality);
    s.snrMed = median(snr);
    s.lostPct = quality.isEmpty() ? 0 : qRound(double(lost) / quality.size());
    for (auto it = byChannel.cbegin(); it != byChannel.cend(); ++it)
        s.channels.push_back({it.key(), racesOn.value(it.key()), median(it.value())});
    // del de mejor calidad al de peor; los que nunca se le vio, al final
    std::stable_sort(s.channels.begin(), s.channels.end(), [&](const ChannelStat &a, const ChannelStat &b) {
        const bool aSeen = !byChannel.value(a.channel).isEmpty(), bSeen = !byChannel.value(b.channel).isEmpty();
        if (aSeen != bSeen) return aSeen;
        return a.quality > b.quality;
    });
    return s;
}

void Log::add(const QVector<Entry> &more) {
    entries += more;
    if (entries.size() > kMaxEntries) entries.remove(0, entries.size() - kMaxEntries);
}

QVector<Entry> Log::of(const QString &pilotId) const {
    QVector<Entry> out;
    for (const Entry &e : entries)
        if (e.pilotId == pilotId) out << e;
    std::stable_sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return a.when > b.when; });
    return out;
}

QByteArray toJson(const Log &l) {
    QJsonArray a;
    for (const Entry &e : l.entries) a.append(toObject(e));
    return QJsonDocument(QJsonObject{{"entries", a}}).toJson(QJsonDocument::Compact);
}

Log parse(const QByteArray &json) {
    Log l;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QLatin1String("entries")).toArray()) {
        const Entry e = fromObject(v.toObject());
        if (!e.pilotId.isEmpty() && e.when.isValid()) l.entries << e;
    }
    if (l.entries.size() > kMaxEntries) l.entries.remove(0, l.entries.size() - kMaxEntries);
    return l;
}

Log load(QSettings &s) { return parse(s.value(QLatin1String(kSettingsKey)).toByteArray()); }
void save(QSettings &s, const Log &l) { s.setValue(QLatin1String(kSettingsKey), QString::fromUtf8(toJson(l))); }

}  // namespace pilotlog
