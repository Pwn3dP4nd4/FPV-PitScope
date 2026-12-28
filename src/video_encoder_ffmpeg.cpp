// Linux: el programa ffmpeg del sistema, con los fotogramas por stdin (src/ffmpeg_cli.h explica por que no se enlaza
// libavcodec). Sin ffmpeg en el PATH, el boton de grabar sale desactivado.
#include <QProcess>
#include <QStandardPaths>

#include "ffmpeg_cli.h"
#include "log.h"
#include "video_encoder.h"

namespace {

// lo que dura como mucho una llamada a ffmpeg que deberia ser inmediata (arrancar, listar codificadores)
constexpr int kQuickMs = 10000;
// lo que se espera a que ffmpeg acabe el archivo al cerrar (vaciar el codificador y escribir el ultimo trozo)
constexpr int kFinishMs = 60000;

QString findFfmpeg() { return QStandardPaths::findExecutable(QStringLiteral("ffmpeg")); }

QString encoderOf(const QString &ffmpeg) {
    QProcess p;
    p.start(ffmpeg, {QStringLiteral("-hide_banner"), QStringLiteral("-encoders")});
    if (!p.waitForFinished(kQuickMs)) {
        p.kill();
        p.waitForFinished();
        return {};
    }
    return ffmpegcli::pickEncoder(QString::fromLocal8Bit(p.readAllStandardOutput()));
}

class FfmpegEncoder final : public VideoEncoder {
public:
    FfmpegEncoder(QString ffmpeg, QString encoder) : ffmpeg_(std::move(ffmpeg)), encoder_(std::move(encoder)) {}
    ~FfmpegEncoder() override {
        if (proc_.state() != QProcess::NotRunning) {
            proc_.kill();
            proc_.waitForFinished();
        }
    }

    bool open(const QString &path, const Params &p, QString *err) override {
        frameBytes_ = qint64(p.width) * p.height * 3 / 2;
        proc_.start(ffmpeg_, ffmpegcli::encodeArgs(p, encoder_, path));
        if (!proc_.waitForStarted(kQuickMs)) return fail(err, "could not start ffmpeg");
        KP_LOGI("video: ffmpeg %s %dx%d %d/%d fps", qPrintable(encoder_), p.width, p.height, p.fpsNum, p.fpsDen);
        return true;
    }

    bool write(const uint8_t *nv12, int64_t, QString *err) override {
        // pts consecutivos (VideoRecorder): el tiempo lo pone -framerate. Esperar a que ffmpeg se lo lleve frena al
        // grabador si ffmpeg no da abasto, en vez de acumular fotogramas en memoria
        if (proc_.write(reinterpret_cast<const char *>(nv12), frameBytes_) != frameBytes_)
            return fail(err, "writing the video failed");
        while (proc_.bytesToWrite() > 0)
            if (!proc_.waitForBytesWritten(kFinishMs)) return fail(err, "writing the video failed");
        return true;
    }

    bool close(QString *err) override {
        proc_.closeWriteChannel();
        if (!proc_.waitForFinished(kFinishMs)) {
            proc_.kill();
            proc_.waitForFinished();
            return fail(err, "could not finish the MP4 file");
        }
        if (proc_.exitStatus() != QProcess::NormalExit || proc_.exitCode() != 0)
            return fail(err, "could not finish the MP4 file");
        return true;
    }

private:
    // el error con lo ultimo que dijo ffmpeg (solo errores: -loglevel error)
    bool fail(QString *err, const char *what) {
        const QString said = QString::fromLocal8Bit(proc_.readAllStandardError()).trimmed().section(u'\n', -1);
        *err = said.isEmpty() ? QString::fromLatin1(what) : QStringLiteral("%1: %2").arg(QLatin1String(what), said);
        return false;
    }

    QString ffmpeg_, encoder_;
    QProcess proc_;
    qint64 frameBytes_ = 0;
};

}  // namespace

std::unique_ptr<VideoEncoder> VideoEncoder::create() {
    const QString ffmpeg = findFfmpeg();
    if (ffmpeg.isEmpty()) return nullptr;
    QString encoder = encoderOf(ffmpeg);
    if (encoder.isEmpty()) return nullptr;
    return std::make_unique<FfmpegEncoder>(ffmpeg, std::move(encoder));
}
QString VideoEncoder::backendName() { return QStringLiteral("ffmpeg"); }
