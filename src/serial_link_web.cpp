#include "serial_link_web.h"

#include <QHash>

#include <emscripten.h>

#include "log.h"

// Los enlaces vivos, por id: el JavaScript avisa por id y un enlace ya destruido no se toca
namespace {
QHash<int, WebSerialLink *> &links() {
    static QHash<int, WebSerialLink *> h;
    return h;
}
int nextId = 1;

std::function<void()> &pluggedCallback() {
    static std::function<void()> f;
    return f;
}

// el resultado de abrir, como lo manda kp_serial_open_js
constexpr int kOk = 0, kNotFound = 1, kUnsupported = 2, kFailed = 3;
}  // namespace

extern "C" {
// El JavaScript pide sitio para n bytes antes de cada aviso, los copia y avisa: sin malloc ni cadenas de C
EMSCRIPTEN_KEEPALIVE char *kp_serial_buffer(int id, int n) {
    WebSerialLink *l = links().value(id);
    if (!l) return nullptr;
    l->scratch().resize(n);
    return l->scratch().data();
}

EMSCRIPTEN_KEEPALIVE void kp_serial_plugged() {
    if (pluggedCallback()) pluggedCallback()();
}

EMSCRIPTEN_KEEPALIVE void kp_serial_event(int id, int kind, int n, int result, int usbId) {
    WebSerialLink *l = links().value(id);
    if (!l) return;
    l->onEvent(static_cast<WebSerialLink::Event>(kind), result, usbId, l->scratch().left(n));
}
}

// Lo de JavaScript esta en serial_link_web.js (kpSerial, enlazado con --pre-js): aqui solo se le llama. Los avisos
// vuelven por kp_serial_buffer / kp_serial_event
EM_JS(void, kp_serial_open_js, (int id, int vid, bool mayAsk), {
    kpSerial.open(id, vid, !!mayAsk, (kind, bytes, result, usbId) => {
        const n = bytes ? bytes.length : 0;
        const p = _kp_serial_buffer(id, n);
        if (n && p) HEAPU8.set(bytes, p);
        _kp_serial_event(id, kind, n, result, usbId);
    });
});

EM_JS(void, kp_serial_write_js, (int id, const char *p, int n), { kpSerial.write(id, HEAPU8.slice(p, p + n)); });

EM_JS(void, kp_serial_close_js, (int id), { kpSerial.close(id); });

EM_JS(void, kp_serial_reset_js, (int id), { kpSerial.reset(id); });

EM_JS(void, kp_serial_watch_js, (int vid), { kpSerial.watch(vid, () => _kp_serial_plugged()); });

void webSerialOnPlug(std::function<void()> plugged) {
    pluggedCallback() = std::move(plugged);
    kp_serial_watch_js(kEspressifVid);
}

WebSerialLink::WebSerialLink(QObject *parent) : SerialLink(parent), id_(nextId++) { links().insert(id_, this); }

WebSerialLink::~WebSerialLink() {
    links().remove(id_);
    kp_serial_close_js(id_);
}

void WebSerialLink::open() {
    if (state_ != State::Closed) return;
    state_ = State::Opening;
    error_.clear();
    kp_serial_open_js(id_, kEspressifVid, mayAsk_);
}

void WebSerialLink::close() {
    state_ = State::Closed;  // si aun se esta abriendo, su aviso lo cierra (onEvent)
    rx_.clear();
    kp_serial_close_js(id_);
}

void WebSerialLink::write(const QByteArray &data) {
    if (state_ == State::Open) kp_serial_write_js(id_, data.constData(), int(data.size()));
}

QByteArray WebSerialLink::readAll() { return std::exchange(rx_, {}); }

void WebSerialLink::resetBoard() {
    if (state_ == State::Open) kp_serial_reset_js(id_);
}

void WebSerialLink::onEvent(Event e, int result, int usbId, const QByteArray &bytes) {
    switch (e) {
    case Event::Opened: {
        if (usbId) name_ = QStringLiteral("USB %1:%2").arg(usbId >> 16, 4, 16, QLatin1Char('0'))
                               .arg(usbId & 0xffff, 4, 16, QLatin1Char('0'));
        if (state_ != State::Opening) {  // se cerro mientras se abria
            if (result == kOk) kp_serial_close_js(id_);
            return;
        }
        error_ = QString::fromUtf8(bytes);
        state_ = result == kOk ? State::Open : State::Closed;
        const Open r = result == kOk ? Open::Ok : result == kNotFound ? Open::NotFound
                     : result == kUnsupported ? Open::Unsupported : Open::Failed;
        if (r == Open::Failed || (r == Open::NotFound && !error_.isEmpty()))
            KP_LOGW("c5: navegador: %s", qUtf8Printable(error_));
        emit openFinished(r);
        return;
    }
    case Event::Data:
        if (state_ != State::Open) return;
        rx_ += bytes;
        emit readyRead();
        return;
    case Event::Lost:
        if (state_ != State::Open) return;
        state_ = State::Closed;
        error_ = QString::fromUtf8(bytes);
        kp_serial_close_js(id_);
        emit lost();
        return;
    }
}
