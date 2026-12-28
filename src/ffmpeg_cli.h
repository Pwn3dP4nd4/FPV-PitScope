#pragma once
#include <QString>
#include <QStringList>

#include "video_encoder.h"

// Grabacion de video en Linux con el programa ffmpeg del sistema (src/video_encoder_ffmpeg.cpp), sin enlazar
// libavcodec: la CI compila con el FFmpeg de Ubuntu y cada distro trae otra version (medido: la release pedia
// libavcodec.so.60 y Arch trae .so.63); enlazado, el binario no arrancaba. Aqui, lo que se le pide a ffmpeg.
namespace ffmpegcli {

// El codificador que usar, de la salida de `ffmpeg -hide_banner -encoders`: libx264, si no libopenh264, si no mpeg4
// (MPEG-4 Part 2, tambien en MP4). Vacio si no hay ninguno.
QString pickEncoder(const QString &encodersOutput);

// Argumentos de ffmpeg para codificar en path los fotogramas NV12 de p que le llegan por stdin.
QStringList encodeArgs(const VideoEncoder::Params &p, const QString &encoder, const QString &path);

}  // namespace ffmpegcli
