#include "heats.h"

#include <QJsonArray>
#include <algorithm>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>
#include <QUuid>

#include "stored_json.h"

namespace heats {
namespace {

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

Pilot *pilotOf(Roster &r, const QString &id) {
    for (Pilot &p : r.pilots)
        if (p.id == id) return &p;
    return nullptr;
}
Heat *heatOf(Roster &r, const QString &id) {
    for (Heat &h : r.heats)
        if (h.id == id) return &h;
    return nullptr;
}

// El canal ya es de otro piloto de la manga. Analogico y HDZero en el mismo canal comparten frecuencia: tambien
bool channelTaken(const Heat &h, const QString &channel, const QString &exceptPilot) {
    for (const Slot &s : h.lineup)
        if (s.channel == channel && s.pilotId != exceptPilot) return true;
    return false;
}

Roster parsePilots(const QJsonArray &arr) {
    Roster r;
    QSet<QString> ids;
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const Pilot p{o.value(QLatin1String("id")).toString(), o.value(QLatin1String("name")).toString().trimmed()};
        if (p.id.isEmpty() || p.name.isEmpty() || ids.contains(p.id)) continue;
        ids.insert(p.id);
        r.pilots.push_back(p);
    }
    return r;
}

QVector<Slot> parseLineup(const Roster &r, const QJsonArray &arr) {
    Heat h;
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const Slot s{o.value(QLatin1String("pilot")).toString(), o.value(QLatin1String("channel")).toString(),
                     o.value(QLatin1String("hdzero")).toBool()};
        const bool repeated = std::any_of(h.lineup.cbegin(), h.lineup.cend(),
                                          [&](const Slot &o2) { return o2.pilotId == s.pilotId; });
        if (s.channel.isEmpty() || !pilot(r, s.pilotId) || repeated || channelTaken(h, s.channel, QString())) continue;
        h.lineup.push_back(s);
    }
    return h.lineup;
}

}  // namespace

const Pilot *pilot(const Roster &r, const QString &id) { return pilotOf(const_cast<Roster &>(r), id); }
const Heat *heat(const Roster &r, const QString &id) { return heatOf(const_cast<Roster &>(r), id); }

QString addPilot(Roster &r, const QString &name) {
    const QString n = name.trimmed();
    if (n.isEmpty()) return {};
    r.pilots.push_back({newId(), n});
    return r.pilots.back().id;
}
QString addHeat(Roster &r, const QString &name) {
    const QString n = name.trimmed();
    if (n.isEmpty()) return {};
    r.heats.push_back({newId(), n, {}});
    return r.heats.back().id;
}

bool renamePilot(Roster &r, const QString &id, const QString &name) {
    Pilot *p = pilotOf(r, id);
    if (!p || name.trimmed().isEmpty()) return false;
    p->name = name.trimmed();
    return true;
}
bool renameHeat(Roster &r, const QString &id, const QString &name) {
    Heat *h = heatOf(r, id);
    if (!h || name.trimmed().isEmpty()) return false;
    h->name = name.trimmed();
    return true;
}

void removePilot(Roster &r, const QString &id) {
    r.pilots.removeIf([&](const Pilot &p) { return p.id == id; });
    for (Heat &h : r.heats) unassign(r, h.id, id);
}
void removeHeat(Roster &r, const QString &id) {
    r.heats.removeIf([&](const Heat &h) { return h.id == id; });
}

bool assign(Roster &r, const QString &heatId, const QString &pilotId, const QString &channel, bool hdzero) {
    Heat *h = heatOf(r, heatId);
    if (!h || !pilot(r, pilotId) || channel.isEmpty() || channelTaken(*h, channel, pilotId)) return false;
    for (Slot &s : h->lineup)
        if (s.pilotId == pilotId) {
            s.channel = channel;
            s.hdzero = hdzero;
            return true;
        }
    h->lineup.push_back({pilotId, channel, hdzero});
    return true;
}
void unassign(Roster &r, const QString &heatId, const QString &pilotId) {
    if (Heat *h = heatOf(r, heatId)) h->lineup.removeIf([&](const Slot &s) { return s.pilotId == pilotId; });
}

Refusal setSlot(Roster &r, const QString &heatId, int index, const Slot &s) {
    Heat *h = heatOf(r, heatId);
    if (!h || index < 0 || index >= h->lineup.size()) return Refusal::NoSuchSlot;
    if (!pilot(r, s.pilotId)) return Refusal::NoSuchPilot;
    if (s.channel.isEmpty()) return Refusal::NoChannel;
    for (int i = 0; i < h->lineup.size(); i++) {
        if (i == index) continue;
        if (h->lineup[i].pilotId == s.pilotId) return Refusal::PilotTaken;
        if (h->lineup[i].channel == s.channel) return Refusal::ChannelTaken;
    }
    h->lineup[index] = s;
    return Refusal::None;
}

QString pinOf(const Slot &s) { return s.hdzero ? QLatin1String("hdz:") + s.channel : s.channel; }

QStringList pinsOf(const Heat &h) {
    QStringList out;
    for (const Slot &s : h.lineup) out << pinOf(s);
    return out;
}

QByteArray toJson(const Roster &r) {
    QJsonArray pilots, heatsArr;
    for (const Pilot &p : r.pilots) pilots.append(QJsonObject{{"id", p.id}, {"name", p.name}});
    for (const Heat &h : r.heats) {
        QJsonArray lineup;
        for (const Slot &s : h.lineup)
            lineup.append(QJsonObject{{"pilot", s.pilotId}, {"channel", s.channel}, {"hdzero", s.hdzero}});
        heatsArr.append(QJsonObject{{"id", h.id}, {"name", h.name}, {"lineup", lineup}});
    }
    return QJsonDocument(QJsonObject{{"pilots", pilots}, {"heats", heatsArr}}).toJson(QJsonDocument::Compact);
}

Roster parse(const QByteArray &json) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    Roster r = parsePilots(root.value(QLatin1String("pilots")).toArray());
    QSet<QString> ids;
    for (const QJsonValue &v : root.value(QLatin1String("heats")).toArray()) {
        const QJsonObject o = v.toObject();
        Heat h{o.value(QLatin1String("id")).toString(), o.value(QLatin1String("name")).toString().trimmed(), {}};
        if (h.id.isEmpty() || h.name.isEmpty() || ids.contains(h.id)) continue;
        ids.insert(h.id);
        h.lineup = parseLineup(r, o.value(QLatin1String("lineup")).toArray());
        r.heats.push_back(h);
    }
    return r;
}

Roster load(QSettings &s) { return parse(readStoredJson(s, kSettingsKey)); }
void save(QSettings &s, const Roster &r) { s.setValue(QLatin1String(kSettingsKey), QString::fromUtf8(toJson(r))); }

}  // namespace heats
