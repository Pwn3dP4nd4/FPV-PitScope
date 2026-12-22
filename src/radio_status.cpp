#include "radio_status.h"

#include <QJsonArray>

#include <limits>

namespace radio {

namespace {
constexpr struct {
    RadioMode mode;
    const char *key;
} kModes[] = {
    {RadioMode::Idle, "idle"}, {RadioMode::Scan, "scan"}, {RadioMode::Watch, "watch"}, {RadioMode::Test, "test"}};

RadioMode parseMode(const QString &s) {
    for (const auto &m : kModes)
        if (s == QLatin1String(m.key)) return m.mode;
    return RadioMode::Unknown;
}

// Un contador del JSON (cuantos bancos, reinicios...): en el JSON es un double. Uno negativo, NaN o que no cabe no
// se convierte tal cual a quint64 (comportamiento indefinido: lo encontro radio_status_fuzz): 0 o el maximo
quint64 counter(const QJsonValue &v) {
    const double d = v.toDouble();
    if (!(d > 0)) return 0;
    constexpr double kTop = 18446744073709551616.0;  // 2^64: el primero que no cabe
    if (d >= kTop) return std::numeric_limits<quint64>::max();
    return static_cast<quint64>(d);
}
}  // namespace

const char *modeKey(RadioMode mode) {
    for (const auto &m : kModes)
        if (m.mode == mode) return m.key;
    return "?";
}

RadioStatus parseStatus(const QJsonObject &o) {
    RadioStatus s;
    s.open = o.value("open").toBool();
    s.usb3 = o.value("usb3").toBool();
    s.chip = o.value("chip").toString();
    s.mode = parseMode(o.value("mode").toString());
    s.rxState = o.value("rx_state").toString();
    s.rxError = o.value("rx_error").toString();
    s.watchMHz = o.value("watch_hz").toDouble() / 1e6;
    s.msps = o.value("watch_msps").toDouble();
    s.fallback = o.value("fallback").toBool();
    s.snrDb = o.contains("snr_db") ? o.value("snr_db").toDouble() : -1;
    s.scanStep = o.value("scan_step").toInt();
    s.scanSteps = o.value("scan_steps").toInt();
    const QJsonObject v = o.value("video").toObject();
    s.locked = v.value("locked").toBool();
    s.lock = v.value("lock").toDouble();
    s.videoStd = v.value("std").toString();
    s.fps = v.value("fps").toDouble();
    s.colour = v.value("colour").toBool();
    if (v.contains("off_mhz")) s.offMHz = v.value("off_mhz").toDouble();
    s.dropped = counter(o.value("dropped"));
    s.restarts = counter(o.value("restarts"));
    s.hdzero = o.value("kind").toString() == QLatin1String("hdzero");
    s.evmDb = v.value("evm_db").toDouble();
    s.unsupported = v.value("unsupported").toBool();
    s.rate = v.value("rate").toDouble();
    s.lateBanks = counter(o.value("late_banks"));
    s.missingPackets = counter(o.value("missing_packets"));
    return s;
}

RxFailure rxFailure(const RadioStatus &s) {
    if (!s.open) return RxFailure::None;
    if (s.rxState == QLatin1String("lost")) {
        // wifi-sdr reabre el adaptador tras el 2.o y el 4.o fallo seguido y, si al buscarlo no esta, tambien dice
        // "lost" (Receiver::worker): puede faltar solo un momento y no es un desenchufado. Solo lo dice el texto.
        // En reposo no se reabre (no hay nada que retomar): se espera, como si se hubiera desenchufado
        const bool reopen = s.rxError.startsWith(QLatin1String("re-open after stream faults failed"));
        return reopen && streaming(s.mode) ? RxFailure::Stuck : RxFailure::Unplugged;
    }
    return s.rxState == QLatin1String("error") && streaming(s.mode) ? RxFailure::Stuck : RxFailure::None;
}

QVector<Pilot> parsePilots(const QJsonObject &o) {
    QVector<Pilot> ps;
    for (const auto &e : o.value("pilots").toArray()) {
        const QJsonObject p = e.toObject();
        Pilot x;
        x.freqMHz = p.value("mhz").toDouble();
        x.snrDb = p.value("snr").toDouble();
        x.name = p.value("name").toString();
        x.stdName = p.value("std").toString();
        x.ageS = p.value("age_s").toInt();
        x.digital = p.value("digital").toString();  // cmake/kepyur_patches.cmake, conjunto "digital"
        x.bwMHz = p.value("bw").toDouble();
        ps.push_back(x);
    }
    return ps;
}

QByteArray pilotsKey(const QVector<Pilot> &pilots) {
    QByteArray key;
    for (const Pilot &x : pilots)
        key += QStringLiteral("%1|%2|%3|%4|%5;")
                   .arg(x.freqMHz, 0, 'f', 1)
                   .arg(x.snrDb, 0, 'f', 1)
                   .arg(x.name, x.stdName, x.digital)
                   .toUtf8();
    return key;
}

}  // namespace radio
