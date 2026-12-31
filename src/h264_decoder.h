// Descomprime los campos en H.264 del puente ESP32-P4 (src/c5_video.h, VFH) con el decodificador del sistema. Windows:
// Media Foundation, que ya viene (h264_decoder_mf.cpp). Linux y la web: ninguno, y el video sigue en JPEG
// (h264_decoder_none.cpp). Uno por flujo: cada imagen se predice de la anterior del suyo.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

class H264Decoder {
public:
    static std::unique_ptr<H264Decoder> create(int width, int height);  // nulo: este sistema no puede
    virtual ~H264Decoder() = default;
    // Una imagen entera de datos (de una en una y en orden) y sale al momento: NV12, width x height x 3 / 2. Vacia: no se
    // ha podido
    virtual std::vector<uint8_t> decode(const std::vector<uint8_t> &data) = 0;
};
