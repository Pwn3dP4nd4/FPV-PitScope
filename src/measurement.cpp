#include "measurement.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QUrlQuery>

#include <cmath>

#include "app_name.h"

namespace measurement {
namespace {

// con estos decimales: un float tal cual ocupa el triple y no dice mas
double rounded(double v, int decimals) {
    const double k = std::pow(10, decimals);
    return std::round(v * k) / k;
}

QString receiverName(receivers::Receiver r) {
    switch (r) {
    case receivers::Receiver::Rtl8812bu: return QStringLiteral("RTL8812BU");
    case receivers::Receiver::Esp32c5: return QStringLiteral("ESP32-C5");
    case receivers::Receiver::None: break;
    }
    return QString();
}

QString systemName(bool hdzero) { return hdzero ? QStringLiteral("hdzero") : QStringLiteral("analog"); }

QJsonObject channel(const advisor::Candidate &c) {
    return {{"channel", QString::fromStdString(c.name)}, {"mhz", c.mhz}, {"system", systemName(c.hdzero)}};
}

QJsonObject pilot(const Pilot &p, bool mine) {
    QJsonObject o{{"mhz", rounded(p.freqMHz, 2)},
                  {"snr_db", rounded(p.snrDb, 1)},
                  {"system", p.isDigital() ? p.digital : systemName(false)},
                  {"channel", p.name},
                  {"age_s", p.ageS},
                  {"mine", mine}};
    if (!p.stdName.isEmpty()) o["video"] = p.stdName;
    if (p.isDigital()) o["width_mhz"] = rounded(p.bwMHz, 1);
    if (!p.altNames.isEmpty()) o["could_be"] = QJsonArray::fromStringList(p.altNames);
    return o;
}

QJsonObject network(const advisor::Wifi &w) {
    return {{"channel", w.ch},
            {"mhz", w.mhz},
            {"peak_db", rounded(w.peak_db, 1)},
            {"mean_db", rounded(w.mean_db, 1)},
            {"duty", rounded(w.duty, 3)},
            {"now", w.now}};
}

QJsonObject pick(const advisor::Pick &p) {
    QJsonObject o = channel(p.r.ch);
    o["noise_db"] = rounded(p.r.noise_db, 1);
    o["burst"] = rounded(p.r.burst, 3);
    o["pinned"] = p.pinned;
    return o;
}

template <class T, class F>
QJsonArray list(const T &items, F toItem) {
    QJsonArray a;
    for (const auto &i : items) a.append(toItem(i));
    return a;
}

}  // namespace

QByteArray toJson(const Measurement &m) {
    QJsonObject o{{"format", "fpv-pitscope-measurement"},
                  {"format_version", kFormatVersion},
                  {"app_version", m.version},
                  {"platform", m.platform},
                  {"os", m.os},
                  {"when", m.when.toUTC().toString(Qt::ISODate)},
                  {"receiver", receiverName(m.receiver)},
                  {"radio", m.radio},
                  {"wifi_region", m.region == advisor::Region::Us ? "US" : "EU"},
                  {"memory_sweeps", m.memorySweeps},
                  {"sweeps", m.data.sweeps},
                  {"clipped_mhz", list(m.data.clippedMHz, [](double f) { return f; })},
                  {"pinned", list(m.pinned, channel)},
                  {"pilots", list(m.data.pilots, [&m](const Pilot &p) { return pilot(p, m.mine.contains(p.airId)); })},
                  {"wifi", list(m.wifi, network)},
                  {"recommended", list(m.picks, pick)},
                  {"spectrum_columns", QJsonArray{"mhz", "mean_db", "peak_db", "duty"}},
                  {"spectrum", list(m.data.bins, [](const SpectrumPoint &b) {
                       return QJsonArray{rounded(b.mhz, 3), rounded(b.meanDb, 1), rounded(b.peakDb, 1),
                                         rounded(b.duty, 3)};
                   })}};
    if (m.data.floorDb != 0) o["floor_db"] = rounded(m.data.floorDb, 1);  // 0: no se sabe (el ESP32-C5 no lo da)
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

QString platformName() {
#if defined(Q_OS_WASM)
    return QStringLiteral("web");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux");
#else
    return QSysInfo::kernelType();
#endif
}

QUrl formUrl(const Measurement &m) {
    QStringList vtx;  // en ingles, como el formulario
    for (const advisor::Candidate &c : m.pinned)
        vtx << QStringLiteral("(brand and model), %1, %2, (power) mW")
                   .arg(c.hdzero ? QStringLiteral("HDZero") : QStringLiteral("analog"), QString::fromStdString(c.name));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("template"), QStringLiteral("measurement.yml"));
    q.addQueryItem(QStringLiteral("adapter"), receiverName(m.receiver));
    if (!vtx.isEmpty()) q.addQueryItem(QStringLiteral("vtx"), vtx.join(QLatin1Char('\n')));
    QUrl url(QLatin1String(kRepoUrl) + QStringLiteral("/issues/new"));
    url.setQuery(q);
    return url;
}

}  // namespace measurement
