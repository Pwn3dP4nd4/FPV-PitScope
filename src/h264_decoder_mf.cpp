// Windows: el decodificador H.264 de Media Foundation, por software (un campo de 544 px es muy poco para la grafica).
// Viene con Windows, salvo en las ediciones N sin el "Media Feature Pack": sin el, create da nulo.
#include "h264_decoder.h"

#include <windows.h>

#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wmcodecdsp.h>

#include <cstring>

#include "log.h"

namespace {

template <class T> void release(T *&p) {
    if (p) p->Release();
    p = nullptr;
}

class MfDecoder final : public H264Decoder {
public:
    MfDecoder(int width, int height) : width_(UINT32(width)), height_(UINT32(height)) {}
    ~MfDecoder() override {
        release(mft_);
        if (mfStarted_) MFShutdown();
        if (comInit_) CoUninitialize();
    }

    HRESULT open() {
        comInit_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));  // si Qt ya lo hizo de otra forma, vale
        HRESULT h = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(h)) return h;
        mfStarted_ = true;
        h = CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&mft_));
        if (SUCCEEDED(h)) h = lowLatency();
        if (SUCCEEDED(h)) h = setInput();
        if (SUCCEEDED(h)) h = setOutput();
        if (SUCCEEDED(h)) h = mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        return h;
    }

    void decode(const std::vector<uint8_t> &data, Done done) override { done(pictureOf(data)); }

private:
    std::vector<uint8_t> pictureOf(const std::vector<uint8_t> &data) {
        IMFSample *in = sampleWith(data);
        const HRESULT h = in ? mft_->ProcessInput(0, in, 0) : E_OUTOFMEMORY;
        release(in);
        std::vector<uint8_t> picture;
        if (FAILED(h)) return picture;
        // la ultima que salga: si alguna se quedo dentro, el retraso no se acumula
        for (std::vector<uint8_t> next; take(next);) picture = std::move(next);
        return picture;
    }

    HRESULT lowLatency() {  // sin esto se guarda varias imagenes antes de dar la primera
        static const GUID kLowLatency = {STATIC_CODECAPI_AVLowLatencyMode};
        IMFAttributes *attr = nullptr;
        HRESULT h = mft_->GetAttributes(&attr);
        if (SUCCEEDED(h)) h = attr->SetUINT32(kLowLatency, TRUE);
        release(attr);
        return h;
    }

    HRESULT setInput() {
        IMFMediaType *t = nullptr;
        HRESULT h = MFCreateMediaType(&t);
        if (SUCCEEDED(h)) h = t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(h)) h = t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        if (SUCCEEDED(h)) h = t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED(h)) h = MFSetAttributeSize(t, MF_MT_FRAME_SIZE, width_, height_);
        if (SUCCEEDED(h)) h = mft_->SetInputType(0, t, 0);
        release(t);
        return h;
    }

    HRESULT setOutput() {  // NV12, y el tamano que diga el flujo
        for (DWORD i = 0;; ++i) {
            IMFMediaType *t = nullptr;
            HRESULT h = mft_->GetOutputAvailableType(0, i, &t);
            if (FAILED(h)) return h;
            GUID sub{};
            if (SUCCEEDED(t->GetGUID(MF_MT_SUBTYPE, &sub)) && sub == MFVideoFormat_NV12) {
                h = MFGetAttributeSize(t, MF_MT_FRAME_SIZE, &outWidth_, &outHeight_);
                if (SUCCEEDED(h)) h = mft_->SetOutputType(0, t, 0);
                release(t);
                return h;
            }
            release(t);
        }
    }

    IMFSample *sampleWith(const std::vector<uint8_t> &data) {
        IMFSample *s = emptySample(DWORD(data.size()));
        IMFMediaBuffer *buf = nullptr;
        BYTE *to = nullptr;
        if (s && SUCCEEDED(s->GetBufferByIndex(0, &buf)) && SUCCEEDED(buf->Lock(&to, nullptr, nullptr))) {
            std::memcpy(to, data.data(), data.size());
            buf->Unlock();
            buf->SetCurrentLength(DWORD(data.size()));
            s->SetSampleTime(time_);
            s->SetSampleDuration(kDuration);
            time_ += kDuration;
        } else {
            release(s);
        }
        release(buf);
        return s;
    }

    static IMFSample *emptySample(DWORD size) {
        IMFSample *s = nullptr;
        IMFMediaBuffer *buf = nullptr;
        HRESULT h = MFCreateMemoryBuffer(size, &buf);
        if (SUCCEEDED(h)) h = MFCreateSample(&s);
        if (SUCCEEDED(h)) h = s->AddBuffer(buf);
        release(buf);
        if (FAILED(h)) release(s);
        return s;
    }

    // Una imagen de las que tenga hechas. La primera vez avisa de que ya sabe el tamano: se acepta y se vuelve a pedir
    bool take(std::vector<uint8_t> &picture) {
        for (int tries = 0; tries < 3; ++tries) {
            MFT_OUTPUT_STREAM_INFO info{};
            if (FAILED(mft_->GetOutputStreamInfo(0, &info))) return false;
            MFT_OUTPUT_DATA_BUFFER out{};
            out.pSample = emptySample(info.cbSize);
            if (!out.pSample) return false;
            DWORD status = 0;
            const HRESULT h = mft_->ProcessOutput(0, 1, &out, &status);
            const bool ok = SUCCEEDED(h) && copy(out.pSample, picture);
            release(out.pSample);
            release(out.pEvents);
            if (h != MF_E_TRANSFORM_STREAM_CHANGE) return ok;
            if (FAILED(setOutput())) return false;
        }
        return false;
    }

    bool copy(IMFSample *s, std::vector<uint8_t> &picture) const {
        IMFMediaBuffer *buf = nullptr;
        BYTE *from = nullptr;
        DWORD size = 0;
        if (FAILED(s->ConvertToContiguousBuffer(&buf))) return false;
        const bool fits = outWidth_ >= width_ && outHeight_ >= height_;
        const bool ok = SUCCEEDED(buf->Lock(&from, nullptr, &size));
        const bool whole = ok && fits && size >= size_t(outWidth_) * outHeight_ * 3 / 2;
        if (whole) {
            picture.resize(size_t(width_) * height_ * 3 / 2);
            uint8_t *to = picture.data();
            const BYTE *uv = from + size_t(outWidth_) * outHeight_;
            for (UINT32 y = 0; y < height_; ++y, to += width_) std::memcpy(to, from + size_t(y) * outWidth_, width_);
            for (UINT32 y = 0; y < height_ / 2; ++y, to += width_) std::memcpy(to, uv + size_t(y) * outWidth_, width_);
        }
        if (ok) buf->Unlock();
        release(buf);
        return whole;
    }

    static constexpr LONGLONG kDuration = 333333;  // 1/30 s: no la mira nadie, pero ha de avanzar
    const UINT32 width_, height_;
    UINT32 outWidth_ = 0, outHeight_ = 0;
    LONGLONG time_ = 0;
    IMFTransform *mft_ = nullptr;
    bool mfStarted_ = false, comInit_ = false;
};

}  // namespace

std::unique_ptr<H264Decoder> H264Decoder::create(int width, int height) {
    auto d = std::make_unique<MfDecoder>(width, height);
    const HRESULT h = d->open();
    if (SUCCEEDED(h)) return d;
    KP_LOGW("video: sin decodificador H.264 de Windows (0x%08lx)", static_cast<unsigned long>(h));
    return nullptr;
}
