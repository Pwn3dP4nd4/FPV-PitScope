// Grabacion de video en Linux con el programa ffmpeg del sistema (src/ffmpeg_cli.h): que codificador se elige de
// `ffmpeg -encoders`, que se le pide y que sin ffmpeg no se puede grabar. Sin ventana ni adaptador.
//   ffmpeg_cli_test        todos los casos; sale con 1 si alguno falla
#include <QCoreApplication>
#include <QTemporaryDir>

#include <cstdio>
#include <string>

#include "ffmpeg_cli.h"
#include "video_encoder.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-60s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// trozo real de `ffmpeg -hide_banner -encoders` (FFmpeg 9, Arch)
const char *kHeader = "Encoders:\n V..... = Video\n ------\n";
const char *kX264 = " V....D libx264              libx264 H.264 / AVC / MPEG-4 AVC (codec h264)\n";
const char *kX264Rgb = " V....D libx264rgb           libx264 H.264 / AVC / MPEG-4 AVC RGB (codec h264)\n";
const char *kOpenH264 = " V....D libopenh264          OpenH264 H.264 / AVC / MPEG-4 AVC / MPEG-4 part 10 (codec h264)\n";
const char *kMpeg4 = " V.S..D mpeg4                MPEG-4 part 2\n";

QString list(std::initializer_list<const char *> lines) {
    QString s = QString::fromLatin1(kHeader);
    for (const char *l : lines) s += QString::fromLatin1(l);
    return s;
}

// el valor que sigue a la opcion opt en args ("" si no esta)
QString after(const QStringList &args, const char *opt) {
    const qsizetype i = args.indexOf(QString::fromLatin1(opt));
    return i >= 0 && i + 1 < args.size() ? args[i + 1] : QString();
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    check(ffmpegcli::pickEncoder(list({kMpeg4, kOpenH264, kX264})) == "libx264", "con libx264: libx264");
    check(ffmpegcli::pickEncoder(list({kMpeg4, kOpenH264})) == "libopenh264", "sin libx264: libopenh264");
    check(ffmpegcli::pickEncoder(list({kX264Rgb, kMpeg4})) == "mpeg4", "libx264rgb no es libx264: mpeg4");
    check(ffmpegcli::pickEncoder(list({})).isEmpty(), "sin H.264 ni MPEG-4: ninguno");
    check(ffmpegcli::pickEncoder(QString()).isEmpty(), "ffmpeg no responde: ninguno");

    const auto p = VideoEncoder::paramsFor(720, 480, 4.0 / 3);
    const QStringList a = ffmpegcli::encodeArgs(p, QStringLiteral("libx264"), QStringLiteral("/tmp/a b.mp4"));
    check(after(a, "-f") == "rawvideo" && after(a, "-pix_fmt") == "nv12", "entrada: NV12 sin cabecera");
    check(after(a, "-s") == "720x480", "entrada: 720x480");
    check(after(a, "-framerate") == "60000/1001", "entrada: 59,94 fotogramas/s");
    check(after(a, "-i") == "pipe:0", "entrada: por stdin");
    check(after(a, "-c:v") == "libx264" && after(a, "-preset") == "veryfast", "libx264, rapido");
    check(after(a, "-b:v") == "8000000", "8 Mbit/s");
    check(after(a, "-vf").contains("setsar=8/9"), "pixel 8:9 (NTSC a 4:3)");
    check(after(a, "-movflags") == "frag_keyframe+empty_moov+default_base_moof", "MP4 fragmentado");
    check(!a.isEmpty() && a.last() == "/tmp/a b.mp4", "el archivo al final, tal cual");
    const QStringList m = ffmpegcli::encodeArgs(p, QStringLiteral("mpeg4"), QStringLiteral("x.mp4"));
    check(!m.contains("-preset"), "mpeg4: sin -preset (es de libx264)");

    {
        QTemporaryDir empty;
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", empty.path().toLocal8Bit());
        check(VideoEncoder::create() == nullptr, "sin ffmpeg en el PATH: no se puede grabar");
        qputenv("PATH", path);
    }

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
