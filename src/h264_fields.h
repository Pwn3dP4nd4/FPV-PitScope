// Los campos en H.264 del puente ESP32-P4, descomprimidos y en el orden en que llegaron. Son dos flujos, uno por tipo
// de campo, cada uno con su decodificador; en el navegador contestan mas tarde, y uno puede adelantar al otro.
#pragma once
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "c5_video.h"
#include "h264_decoder.h"

class H264Fields {
public:
    using Make = std::function<std::unique_ptr<H264Decoder>(int width, int height)>;
    using Out = std::function<void(const c5::CodedField &f, const std::vector<uint8_t> &nv12)>;  // vacia: no se pudo
    H264Fields(Make make, Out out) : make_(std::move(make)), out_(std::move(out)) {}
    H264Fields(const H264Fields &) = delete;
    void add(const c5::CodedField &f);
    bool failed() const;  // muchos seguidos sin una imagen: no hay forma

private:
    struct Waiting {
        c5::CodedField field;  // sin sus datos
        std::optional<std::vector<uint8_t>> nv12;
    };
    void decoded(unsigned seq, std::vector<uint8_t> nv12);

    Make make_;
    Out out_;
    c5::H264Gate gate_;
    std::deque<Waiting> waiting_;
    std::unique_ptr<H264Decoder> decoder_[2];
    int width_ = 0, height_ = 0;
    int failed_ = 0;
};
