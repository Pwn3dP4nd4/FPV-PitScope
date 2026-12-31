// El video del ESP32-C5 de verdad, sin la ventana (como radio_live con el adaptador): abre la placa con C5Backend,
// escanea (o ve --watch MHz), y guarda unas imagenes en PNG. Solo la placa: no abre el RTL8812BU ni toca el .ini.
//   c5_live DIR [--watch MHz] [--seconds N] [--switch N]
// --switch N: cada N s, de nitido a fluido y al reves (como el engranaje)
// Lo que manda la placa, tal cual: con KP_C5_RAW=fichero (C5Backend), para reproducirlo despues en las pruebas.
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QTimer>

#include <cstdio>

#include "c5_backend.h"
#include "radio_status.h"
#include "serial_link_qt.h"

namespace {
struct Args {
    QString dir;
    double watchMHz = 0;
    int seconds = 20;
    int switchS = 0;
};

Args parse(const QStringList &a) {
    Args r;
    for (int i = 1; i < a.size(); ++i) {
        if (a[i] == QLatin1String("--watch") && i + 1 < a.size()) r.watchMHz = a[++i].toDouble();
        else if (a[i] == QLatin1String("--seconds") && i + 1 < a.size()) r.seconds = a[++i].toInt();
        else if (a[i] == QLatin1String("--switch") && i + 1 < a.size()) r.switchS = a[++i].toInt();
        else r.dir = a[i];
    }
    return r;
}

// lo que se ha visto, para el resumen y para no repetir lineas
struct Seen {
    int frames = 0, saved = 0;
    QString lastLine;
    qint64 lastSaveMs = -10000;
};
}  // namespace

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const Args args = parse(app.arguments());
    if (args.dir.isEmpty()) {
        std::fprintf(stderr, "uso: c5_live DIR [--watch MHz] [--seconds N] [--switch N]\n");
        return 2;
    }
    QDir().mkpath(args.dir);
    qRegisterMetaType<RadioStatus>();
    qRegisterMetaType<QVector<Pilot>>();

    C5Backend c5(new QtSerialLink);
    Seen seen;
    QElapsedTimer clock;
    clock.start();
    const auto say = [&clock](const QString &s) {
        std::printf("%6.1f s  %s\n", clock.elapsed() / 1000.0, qPrintable(s));
        std::fflush(stdout);
    };
    QObject::connect(&c5, &Backend::message, [&](const QString &m) { say(QStringLiteral("aviso: ") + m); });
    QObject::connect(&c5, &Backend::lost, [&](const QString &m) {
        say(QStringLiteral("perdida: ") + m);
        app.exit(1);
    });
    QObject::connect(&c5, &Backend::opened, [&](bool ok, const QString &err) {
        if (!ok) {
            say(QStringLiteral("no se abre: ") + err);
            app.exit(1);
            return;
        }
        say(QStringLiteral("abierta"));
        if (args.watchMHz > 0) c5.watch(args.watchMHz);
        else c5.startScan();
    });
    QObject::connect(&c5, &Backend::pilotsChanged, [&](const QVector<Pilot> &ps) {
        QStringList l;
        for (const Pilot &p : ps)
            l << QStringLiteral("%1 MHz %2 dB").arg(p.freqMHz, 0, 'f', 0).arg(p.snrDb, 0, 'f', 1);
        say(QStringLiteral("pilotos: ") + (l.isEmpty() ? QStringLiteral("ninguno") : l.join(QStringLiteral(", "))));
    });
    QObject::connect(&c5, &Backend::statusChanged, [&](const RadioStatus &s) {
        const QString line = QStringLiteral("%1 %2 MHz %3 %4 %5 fps")
                                 .arg(QLatin1String(radio::modeKey(s.mode)))
                                 .arg(s.watchMHz, 0, 'f', 0)
                                 .arg(s.locked ? QStringLiteral("enganchado") : QStringLiteral("sin enganche"))
                                 .arg(s.videoStd)
                                 .arg(s.fps, 0, 'f', 1);
        if (line != seen.lastLine) say(line);
        seen.lastLine = line;
    });
    // una imagen cada 2 s, como mucho 8
    QObject::connect(&c5, &Backend::frameReady, [&](const QImage &img, qint64) {
        ++seen.frames;
        if (seen.saved < 8 && clock.elapsed() - seen.lastSaveMs >= 2000) {
            const QString f = QStringLiteral("%1/c5-%2.png").arg(args.dir).arg(seen.saved++);
            img.save(f);
            seen.lastSaveMs = clock.elapsed();
            say(QStringLiteral("imagen %1x%2 -> %3").arg(img.width()).arg(img.height()).arg(f));
        }
        c5.frameConsumed();
    });
    bool sharp = true;
    QTimer switcher;
    QObject::connect(&switcher, &QTimer::timeout, [&] {
        sharp = !sharp;
        say(QStringLiteral("cambio a %1 (%2 imagenes hasta ahora)").arg(sharp ? "nitido" : "fluido").arg(seen.frames));
        c5.setVideoDetail(sharp ? VideoDetail::Sharp : VideoDetail::Smooth);
    });
    if (args.switchS > 0) switcher.start(args.switchS * 1000);
    QTimer::singleShot(args.seconds * 1000, &app, [&] {
        const double perS = seen.frames / double(args.seconds);
        say(QStringLiteral("fin: %1 imagenes, %2 por segundo").arg(seen.frames).arg(perS, 0, 'f', 1));
        c5.stop();
        c5.closeDevice();
        app.exit(0);
    });
    QTimer::singleShot(0, &c5, &Backend::openDevice);  // dentro del bucle: un fallo inmediato puede salir
    return app.exec();
}
