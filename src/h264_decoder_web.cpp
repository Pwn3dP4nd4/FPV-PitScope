// La web: el decodificador H.264 del navegador (WebCodecs). Su JavaScript esta en h264_decoder_web.js (kpH264, enlazado
// con --pre-js): aqui solo se le llama. Cada campo hecho vuelve por kp_h264_buffer / kp_h264_done.
#include "h264_decoder.h"

#include <emscripten.h>

#include <unordered_map>
#include <utility>

// send(key, nv12 o null), uno por campo
EM_JS(bool, kp_h264_supported_js, (), { return kpH264.supported(); });

EM_JS(void, kp_h264_open_js, (int id, int width, int height), {
    kpH264.open(id, width, height, (key, nv12) => {
        const n = nv12 ? nv12.length : 0;
        const p = _kp_h264_buffer(id, n);
        if (n && p) HEAPU8.set(nv12, p);
        _kp_h264_done(id, key);
    });
});

EM_JS(void, kp_h264_decode_js, (int id, int key, const uint8_t *p, int n), {
    kpH264.decode(id, key, HEAPU8.slice(p, p + n));
});

EM_JS(void, kp_h264_close_js, (int id), { kpH264.close(id); });

namespace {

class WebDecoder;
// Los vivos, por id: el JavaScript avisa por id, y uno ya destruido no se toca
std::unordered_map<int, WebDecoder *> &decoders() {
    static std::unordered_map<int, WebDecoder *> d;
    return d;
}
WebDecoder *find(int id) {
    const auto it = decoders().find(id);
    return it == decoders().end() ? nullptr : it->second;
}
int nextId = 1;

class WebDecoder final : public H264Decoder {
public:
    WebDecoder(int width, int height) : id_(nextId++) {
        decoders()[id_] = this;
        kp_h264_open_js(id_, width, height);
    }
    ~WebDecoder() override {
        decoders().erase(id_);
        kp_h264_close_js(id_);
    }

    void decode(const std::vector<uint8_t> &data, Done done) override {
        const int key = nextKey_++;
        waiting_[key] = std::move(done);
        kp_h264_decode_js(id_, key, data.data(), int(data.size()));
    }

    uint8_t *buffer(int n) {
        picture_.resize(size_t(n));
        return picture_.data();
    }
    void finished(int key) {  // despues de done puede que ya no exista
        auto work = waiting_.extract(key);
        if (work) work.mapped()(std::exchange(picture_, {}));
    }

private:
    const int id_;
    int nextKey_ = 0;
    std::unordered_map<int, Done> waiting_;
    std::vector<uint8_t> picture_;  // la que el JavaScript esta copiando
};

}  // namespace

extern "C" {
EMSCRIPTEN_KEEPALIVE uint8_t *kp_h264_buffer(int id, int n) {
    WebDecoder *d = find(id);
    return d ? d->buffer(n) : nullptr;
}

EMSCRIPTEN_KEEPALIVE void kp_h264_done(int id, int key) {
    if (WebDecoder *d = find(id)) d->finished(key);
}
}

std::unique_ptr<H264Decoder> H264Decoder::create(int width, int height) {
    if (!kp_h264_supported_js()) return nullptr;
    return std::make_unique<WebDecoder>(width, height);
}
