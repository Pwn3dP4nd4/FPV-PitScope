// Descomprime los campos en H.264 del puente ESP32-P4 (src/c5_video.h, VFH) con el decodificador del sistema. Windows:
// Media Foundation, que ya viene (h264_decoder_mf.cpp). La web: el del navegador (h264_decoder_web.cpp). Linux:
// ninguno, y el video sigue en JPEG (h264_decoder_none.cpp). Uno por flujo: cada imagen se predice de la anterior del
// suyo.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class H264Decoder {
public:
    static std::unique_ptr<H264Decoder> create(int width, int height);  // nulo: este sistema no puede
    virtual ~H264Decoder() = default;
    // NV12, width x height x 3 / 2. Vacia: no se ha podido
    using Done = std::function<void(std::vector<uint8_t> nv12)>;
    // Una imagen entera de datos, de una en una y en orden. done, una vez: antes de volver (Windows) o mas tarde, desde
    // el bucle de eventos (el navegador). Destruido el decodificador, ya no llega
    virtual void decode(const std::vector<uint8_t> &data, Done done) = 0;
};
