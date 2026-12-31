// Sin decodificador de H.264 (Linux, web): el puente manda JPEG (src/c5_backend.cpp)
#include "h264_decoder.h"

std::unique_ptr<H264Decoder> H264Decoder::create(int, int) { return nullptr; }
