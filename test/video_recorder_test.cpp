// Grabacion de video (src/video_recorder.cpp) con el codificador del sistema y fotogramas sinteticos, sin adaptador:
// un MP4 con los fotogramas pedidos, un rato sin senal que se salta, un receptor que da menos imagenes por segundo
// que el video y una grabacion sin ningun fotograma.
//   video_recorder_test        todos los casos; sale con 1 si alguno falla (sin codificador: no hay nada que probar)
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <optional>
#include <string>

#include "video_recorder.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-60s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// Lo mas que se espera a finished(). Medido en el runner de Windows de la CI: Media Foundation tardo 17,3 s en un
// fotograma (al arrancar en frio) y la grabacion acabo bien pasados los 20 s que se esperaban antes. Solo es un
// tope: en cuanto llega finished() se sigue
constexpr int kWaitMs = 120000;

struct Source {
    int gapAt = -1;       // un segundo sin senal antes de este fotograma
    int period = 1;       // un fotograma cada tantos 1/59,94 s
    qint64 jitterNs = 0;  // los impares llegan este rato tarde
};

// graba n fotogramas de 720x480 al ritmo de src y espera a finished(); sin valor si no llega en kWaitMs
std::optional<VideoRecorder::Result> record(const QString &path, int n, const Source &src = {}) {
    VideoRecorder rec;
    std::optional<VideoRecorder::Result> out;
    QEventLoop loop;
    QObject::connect(&rec, &VideoRecorder::finished, &loop, [&](const VideoRecorder::Result &r) {
        out = r;
        loop.quit();
    });
    if (!rec.start(path, 4.0 / 3)) return VideoRecorder::Result{};
    const qint64 frameNs = 1001000000LL / 60;
    qint64 ns = 1;
    for (int i = 0; i < n; i++) {
        QImage img(720, 480, QImage::Format_RGBX8888);
        img.fill(QColor::fromHsv((i * 7) % 360, 200, 200));
        if (i == src.gapAt) ns += 60 * frameNs;  // un segundo sin senal
        rec.push(img, ns + (i % 2 ? src.jitterNs : 0));
        ns += src.period * frameNs;
    }
    QElapsedTimer t;
    t.start();
    rec.stop();
    if (!out) {
        QTimer::singleShot(kWaitMs, &loop, &QEventLoop::quit);
        loop.exec();
    }
    std::printf("  (%d fotogramas: %.1f s hasta finished%s)\n", n, t.elapsed() / 1000.0, out ? "" : ", NO LLEGO");
    return out;
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    qRegisterMetaType<VideoRecorder::Result>();
    if (!VideoRecorder::available()) {
        std::printf("sin codificador de video en esta compilacion: nada que probar\n");
        return 0;
    }
    QTemporaryDir dir;
    {
        const QString path = dir.filePath(QStringLiteral("rec.mp4"));
        const auto rec = record(path, 90, {.gapAt = 45});
        check(rec.has_value(), "90 fotogramas: la grabacion acaba (finished)");
        const auto r = rec.value_or(VideoRecorder::Result{});
        check(r.ok && r.error.isEmpty(), "90 fotogramas: sin error");
        check(r.frames == 90, "90 fotogramas: los 90 escritos");
        check(r.seconds > 1.4 && r.seconds < 1.6, "el segundo sin senal se salta: ~1,5 s de video");
        check(QFileInfo(path).size() > 1000, "el MP4 existe y tiene algo");
    }
    {
        // El C5 con el puente P4 da unas 15 imagenes por segundo: 18 s de grabacion quedaban en 3,7 s, acelerados
        const auto r = record(dir.filePath(QStringLiteral("slow.mp4")), 30, {.period = 4})
                           .value_or(VideoRecorder::Result{});
        check(r.ok && r.frames == 30, "15 imagenes por segundo: las 30 escritas");
        check(r.seconds > 1.9 && r.seconds < 2.1, "15 imagenes por segundo: 2 s grabados duran 2 s");
    }
    {
        const auto r = record(dir.filePath(QStringLiteral("jitter.mp4")), 90, {.jitterNs = 14000000})
                           .value_or(VideoRecorder::Result{});
        check(r.ok && r.frames == 90, "llegada irregular: los 90 escritos");
        check(r.seconds > 1.45 && r.seconds < 1.55, "llegada irregular: 1,5 s duran 1,5 s");
    }
    {
        const QString path = dir.filePath(QStringLiteral("empty.mp4"));
        const auto rec = record(path, 0);
        check(rec.has_value(), "sin fotogramas: la grabacion acaba (finished)");
        const auto r = rec.value_or(VideoRecorder::Result{});
        check(r.noPicture && r.frames == 0 && r.error.isEmpty(), "sin fotogramas: noPicture, sin error");
        check(!QFileInfo::exists(path), "sin fotogramas: no queda archivo");
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
