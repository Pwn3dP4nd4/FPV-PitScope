#include "rotorhazard.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <optional>

#include "channel_advisor.h"

namespace rotorhazard {
namespace {

// el contexto de traduccion de siempre (estos textos estaban en ChannelAnalyzer): lupdate lo toma de la macro
struct T {
    Q_DECLARE_TR_FUNCTIONS(ChannelAnalyzer)
};

// Una frecuencia de RotorHazard es la de su canal, en MHz enteros: R1 5658. 1 MHz de margen por si se redondea
constexpr double kSameChannelMhz = 1;

std::optional<Status> statusOf(const QString &s) {
    if (s == QLatin1String("ready")) return Status::Ready;
    if (s == QLatin1String("staging")) return Status::Staging;
    if (s == QLatin1String("racing")) return Status::Racing;
    if (s == QLatin1String("done")) return Status::Done;
    return std::nullopt;
}

QVector<Lap> lapsOf(const QJsonArray &a) {
    QVector<Lap> out;
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        const int number = o.value(QLatin1String("number")).toInt(-1);
        const double at = o.value(QLatin1String("at_ms")).toDouble(-1);
        const double time = o.value(QLatin1String("time_ms")).toDouble(-1);
        if (number >= 0 && at >= 0 && time >= 0) out.push_back({number, at / 1000, time / 1000});
    }
    return out;
}

Seat seatOf(const QJsonObject &o) {
    const QJsonObject p = o.value(QLatin1String("pilot")).toObject();
    QString who = p.value(QLatin1String("callsign")).toString().trimmed();
    if (who.isEmpty()) who = p.value(QLatin1String("name")).toString().trimmed();
    return {who, o.value(QLatin1String("frequency")).toDouble(), o.value(QLatin1String("band")).toString(),
            o.value(QLatin1String("channel")).toInt(), lapsOf(o.value(QLatin1String("laps")).toArray())};
}

// El canal de PitScope de un puesto: el mas cercano a su frecuencia (R3 5732 y B1 5733); si hay dos en la misma (R7
// y F8), el nombre que da RotorHazard
QString channelOf(const Seat &s, const std::vector<advisor::Candidate> &channels) {
    if (s.mhz <= 0) return {};
    const QString named = s.band + QString::number(s.channel);
    QString found;
    double best = kSameChannelMhz;
    for (const advisor::Candidate &c : channels) {
        const double d = std::abs(c.mhz - s.mhz);
        const QString n = QString::fromStdString(c.name);
        if (d < best || (d <= best && (found.isEmpty() || n == named))) {
            best = d;
            found = n;
        }
    }
    return found;
}

QString pilotNamed(heats::Roster &r, const QString &name) {
    for (const heats::Pilot &p : r.pilots)
        if (p.name.compare(name, Qt::CaseInsensitive) == 0) return p.id;
    return heats::addPilot(r, name);
}

}  // namespace

Reply parse(const QByteArray &json) {
    Reply r;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (!o.value(QLatin1String("format")).isDouble()) return r;  // otra pagina, o el error del plugin
    r.format = o.value(QLatin1String("format")).toInt();
    if (r.format != kFormat) {
        r.problem = Problem::OtherFormat;
        return r;
    }
    const auto status = statusOf(o.value(QLatin1String("status")).toString());
    if (!status || !o.value(QLatin1String("seats")).isArray()) return r;
    const QJsonObject heat = o.value(QLatin1String("heat")).toObject();
    r.state.heatId = heat.value(QLatin1String("id")).toInt();
    r.state.heatName = heat.value(QLatin1String("name")).toString().trimmed();
    r.state.status = *status;
    r.state.plugin = o.value(QLatin1String("plugin")).toString();
    const QJsonValue elapsed = o.value(QLatin1String("elapsed_ms"));
    if (elapsed.isDouble()) r.state.elapsedS = elapsed.toDouble() / 1000;
    for (const QJsonValue &v : o.value(QLatin1String("seats")).toArray()) r.state.seats.push_back(seatOf(v.toObject()));
    r.problem = Problem::None;
    return r;
}

QString problemText(const Reply &r) {
    switch (r.problem) {
    case Problem::None: break;
    case Problem::OtherFormat:
        return T::tr("Its FPV-PitScope plugin speaks version %1 and this app version %2: update the older one.")
            .arg(r.format)
            .arg(kFormat);
    case Problem::NotState:
        return T::tr("The timer answers, but without the FPV-PitScope plugin: install it from Settings > Plugins "
                     "> Community Plugins in RotorHazard.");
    }
    return {};
}

QString noAnswerText(const QString &why) {
    return T::tr("No answer from the timer (%1): is it on and on this network?").arg(why);
}

QString baseUrl(const QString &typed) {
    QString t = typed.trimmed();
    if (t.isEmpty()) return {};
    if (!t.contains(QLatin1String("://"))) t.prepend(QLatin1String("http://"));
    const QUrl u(t, QUrl::StrictMode);
    const bool web = u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https");
    if (!u.isValid() || u.host().isEmpty() || !web) return {};
    QUrl base;  // no a mano: host() da una IPv6 sin sus corchetes
    base.setScheme(u.scheme());
    base.setHost(u.host());
    base.setPort(u.port(kDefaultPort));
    return base.toString();
}

QString stateUrl(const QString &base) { return base + QLatin1String("/fpvpitscope/state"); }

Lineup lineupOf(heats::Roster &roster, const State &s, const std::vector<advisor::Candidate> &channels) {
    const bool practice = s.heatId == 0;  // sin manga ni pilotos: lo que se vuela son las frecuencias de sus nodos
    Lineup l;
    for (int i = 0; i < s.seats.size(); i++) {
        const Seat &seat = s.seats[i];
        if (practice ? seat.mhz <= 0 : seat.pilot.isEmpty()) continue;
        const QString ch = channelOf(seat, channels);
        const bool taken =
            std::any_of(l.lineup.cbegin(), l.lineup.cend(), [&](const heats::Slot &o) { return o.channel == ch; });
        if (practice && taken) continue;  // dos nodos en el mismo canal: basta con fijarlo una vez
        if (ch.isEmpty() || taken) {
            l.skipped << (practice ? QStringLiteral("%1 MHz").arg(seat.mhz) : seat.pilot);
            continue;
        }
        l.lineup.push_back({practice ? QString() : pilotNamed(roster, seat.pilot), ch, false});
        l.seats.push_back(i);
    }
    return l;
}


RaceCmd raceCommand(Status was, Status now) {
    if (now == Status::Racing && was != Status::Racing) return RaceCmd::Start;
    if (was == Status::Racing && now != Status::Racing) return RaceCmd::Stop;
    return RaceCmd::None;
}

}  // namespace rotorhazard
