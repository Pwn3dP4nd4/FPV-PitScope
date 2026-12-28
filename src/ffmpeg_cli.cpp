#include "ffmpeg_cli.h"

#include <QSet>

namespace ffmpegcli {

QString pickEncoder(const QString &encodersOutput) {
    // cada codificador de video es una linea " V....D <nombre>  <descripcion>"
    QSet<QString> video;
    for (const QString &line : encodersOutput.split(u'\n')) {
        const QStringList t = line.simplified().split(u' ');
        if (t.size() >= 2 && t[0].size() == 6 && t[0].startsWith(u'V')) video.insert(t[1]);
    }
    for (const char *n : {"libx264", "libopenh264", "mpeg4"})
        if (video.contains(QString::fromLatin1(n))) return QString::fromLatin1(n);
    return {};
}

QStringList encodeArgs(const VideoEncoder::Params &p, const QString &encoder, const QString &path) {
    const auto ratio = [](int n, int d) { return QStringLiteral("%1/%2").arg(n).arg(d); };
    QStringList a = {QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-nostdin"),
                     // entrada: los fotogramas NV12 tal cual, uno tras otro, por stdin
                     QStringLiteral("-f"), QStringLiteral("rawvideo"),
                     QStringLiteral("-pix_fmt"), QStringLiteral("nv12"),
                     QStringLiteral("-s"), QStringLiteral("%1x%2").arg(p.width).arg(p.height),
                     QStringLiteral("-framerate"), ratio(p.fpsNum, p.fpsDen), QStringLiteral("-i"),
                     QStringLiteral("pipe:0"), QStringLiteral("-c:v"), encoder};
    if (encoder == QLatin1String("libx264")) a << QStringLiteral("-preset") << QStringLiteral("veryfast");
    a << QStringLiteral("-b:v") << QString::number(p.bitrate)
      << QStringLiteral("-g") << QString::number(2 * p.fpsNum / p.fpsDen)  // un fotograma clave cada ~2 s
      << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
      << QStringLiteral("-vf") << QStringLiteral("setsar=%1").arg(ratio(p.sarNum, p.sarDen))
      << QStringLiteral("-color_primaries") << QStringLiteral("smpte170m")
      << QStringLiteral("-color_trc") << QStringLiteral("smpte170m")
      << QStringLiteral("-colorspace") << QStringLiteral("smpte170m")
      << QStringLiteral("-color_range") << QStringLiteral("tv")
      // MP4 fragmentado: indice por trozos (uno por fotograma clave) junto a los datos; un cierre brusco solo pierde
      // el ultimo trozo y no todo el archivo
      << QStringLiteral("-movflags") << QStringLiteral("frag_keyframe+empty_moov+default_base_moof")
      << QStringLiteral("-f") << QStringLiteral("mp4") << QStringLiteral("-y") << path;
    return a;
}

}  // namespace ffmpegcli
