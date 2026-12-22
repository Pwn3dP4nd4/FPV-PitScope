#include "status_text.h"

#include <QCoreApplication>

#include "channel_names.h"

namespace statustext {

namespace {
// el contexto de traduccion de siempre (estos textos estaban en MainWindow): lupdate lo toma de la macro
struct T {
    Q_DECLARE_TR_FUNCTIONS(MainWindow)
};


QString watchOsd(const RadioStatus &s, const Pilot *digital) {
    const auto system = s.hdzero ? VideoSystem::HDZero : digital ? digital->system() : VideoSystem::Analog;
    const QString ch = chnames::resolve(s.watchMHz, system).label();  // "R5/A4/F4" mientras no se elija
    QString osd = QStringLiteral("%1%2 MHz").arg(ch.isEmpty() ? QString() : ch + QStringLiteral("  "))
                      .arg(s.watchMHz, 0, 'f', 0);
    if (s.snrDb >= 0) osd += QStringLiteral("  SNR %1 dB").arg(s.snrDb, 0, 'f', 0);
    if (s.unsupported) return osd + QStringLiteral("  ") + T::tr("%1: this video mode cannot be shown").arg(s.videoStd);
    if (s.hdzero && !s.locked) return osd + QStringLiteral("  ") + T::tr("HDZero: no picture yet");
    if (digital) return osd + QStringLiteral("  ") + T::tr("%1 (digital, no picture)").arg(digitalKind(*digital));
    if (!s.locked) return osd + QStringLiteral("  ") + T::tr("no sync");
    return osd + QStringLiteral("  ") + (s.colour ? s.videoStd : T::tr("%1 B/W").arg(s.videoStd));
}

QString modeName(const RadioStatus &s) {
    switch (s.mode) {
    case RadioMode::Idle: return T::tr("idle");
    case RadioMode::Scan: return T::tr("scan");
    case RadioMode::Watch: return T::tr("watch");
    case RadioMode::Test: return T::tr("test");
    case RadioMode::Unknown: break;
    }
    return T::tr("unknown");
}

QString devInfo(const RadioStatus &s) {
    QString t = QStringLiteral("chip: %1  USB %2\n").arg(s.chip, s.usb3 ? "3" : "2");
    t += T::tr("mode: %1  rx: %2").arg(modeName(s), s.rxState) + QLatin1Char('\n');
    // Al escanear, cada cambio de frecuencia reinicia el stream: el contador solo dice algo al ver un canal.
    if (s.mode != RadioMode::Watch) return t + T::tr("dropped: %1").arg(s.dropped);
    t += T::tr("%1 MS/s%2  lock %3%  %4 fps")
             .arg(s.msps, 0, 'f', 0)
             .arg(s.fallback ? T::tr(" (fallback)") : QString())
             .arg(s.lock * 100, 0, 'f', 0)
             .arg(s.fps, 0, 'f', 1) + QLatin1Char('\n');
    t += T::tr("dropped: %1  restarts: %2").arg(s.dropped).arg(s.restarts);
    if (s.hdzero)
        t += QLatin1Char('\n') + T::tr("HDZero: EVM %1 dB  late banks: %2  missing packets: %3")
                                     .arg(s.evmDb, 0, 'f', 1).arg(s.lateBanks).arg(s.missingPackets);
    return t;
}

void addLine(QString &t, const QString &line) { t += (t.isEmpty() ? QString() : QStringLiteral("\n")) + line; }
}  // namespace

QString digitalKind(const Pilot &p) {
    if (p.digital == QLatin1String("hdzero")) return T::tr("HDZero");
    if (p.digital == QLatin1String("hdzero_narrow")) return T::tr("HDZero narrow");
    if (p.digital == QLatin1String("dji")) return T::tr("DJI %1 MHz").arg(p.bwMHz, 0, 'f', 0);
    return T::tr("digital %1 MHz").arg(p.bwMHz, 0, 'f', 0);
}

QString osd(const RadioStatus &s, const Pilot *digital) {
    if (s.mode == RadioMode::Scan) return T::tr("Scanning %1/%2").arg(s.scanStep + 1).arg(qMax(1, s.scanSteps));
    if (s.mode == RadioMode::Watch) return watchOsd(s, digital);
    return QString();
}

QString info(const RadioStatus &s, bool devMode) {
    if (!s.open) return QString();
    QString t = devMode ? devInfo(s) : QString();
    // Errores y avisos: tambien sin el modo desarrollador
    if (!s.rxError.isEmpty()) addLine(t, T::tr("error: %1").arg(s.rxError));
    // el ESP32-C5 (C5Backend) es siempre USB 2 y no lo necesita: manda el espectro ya calculado
    const bool wantsUsb3 = s.chip != QLatin1String("demo") && s.chip != QLatin1String("esp32c5");
    if (!s.usb3 && wantsUsb3) addLine(t, T::tr("WARNING: USB 2, no 40 MS/s. Use a USB 3 port."));
    return t;
}

}  // namespace statustext
