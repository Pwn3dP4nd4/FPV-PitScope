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

EMSCRIPTEN_KEEPALIVE void kp_serial_event(int id, int kind, int n, int result, int usbId) {
    WebSerialLink *l = links().value(id);
    if (!l) return;
    l->onEvent(static_cast<WebSerialLink::Event>(kind), result, usbId, l->scratch().left(n));
}
}

// Abrir y leer hasta que se cierre o se pierda. Los avisos: send(tipo, bytes, resultado, usbId), en el orden de
// WebSerialLink::Event. La placa ya autorizada no pregunta; si no hay, el selector necesita un gesto del usuario
// (navigator.userActivation): sin el, NotFound (al abrir la pagina, sin molestar).
EM_JS(void, kp_serial_open_js, (int id, int vid), {
    const S = globalThis.__kpSerial = globalThis.__kpSerial || {};
    const send = (kind, bytes, result, usbId) => {
        const n = bytes ? bytes.length : 0;
        const p = _kp_serial_buffer(id, n);
        if (n && p) HEAPU8.set(bytes, p);
        _kp_serial_event(id, kind, n, result, usbId);
    };
    const text = (e) => new TextEncoder().encode(String(e && e.message ? e.message : e));
    if (!('serial' in navigator)) { send(0, null, 2, 0); return; }
    (async () => {
        let port;
        try {
            port = (await navigator.serial.getPorts()).find((p) => p.getInfo().usbVendorId === vid);
            if (!port) {
                if (navigator.userActivation && !navigator.userActivation.isActive) { send(0, null, 1, 0); return; }
                port = await navigator.serial.requestPort({filters: [{usbVendorId: vid}]});
            }
        } catch (e) {
            send(0, text(e), e && e.name === 'NotFoundError' ? 1 : 3, 0);  // NotFoundError: no eligio ninguna
            return;
        }
        const info = port.getInfo();
        const usbId = ((info.usbVendorId || 0) << 16) | (info.usbProductId || 0);
        try {
            await port.open({baudRate: 115200});  // CDC: la velocidad no cuenta
        } catch (e) {
            send(0, text(e), 3, usbId);
            return;
        }
        const st = S[id] = {port, writer: port.writable.getWriter(), reader: port.readable.getReader(), closing: false};
        send(0, null, 0, usbId);
        try {
            for (;;) {
                const {value, done} = await st.reader.read();
                if (done) break;
                if (value && value.length) send(1, value, 0, 0);
            }
        } catch (e) {
            if (!st.closing) send(2, text(e), 0, 0);  // desenchufada: "The device has been lost"
            return;
        }
        if (!st.closing) send(2, text('closed'), 0, 0);
    })();
});

EM_JS(void, kp_serial_write_js, (int id, const char *p, int n), {
    const st = globalThis.__kpSerial && globalThis.__kpSerial[id];
    if (!st) return;
    st.writer.write(HEAPU8.slice(p, p + n)).catch(() => {});  // en orden: el writer los encola
});

// Cerrar sin esperar: lo escrito sale antes (writer.close espera a que salga), luego el puerto
EM_JS(void, kp_serial_close_js, (int id), {
    const S = globalThis.__kpSerial;
    const st = S && S[id];
    if (!st) return;
    delete S[id];
    st.closing = true;
    (async () => {
        try { await st.reader.cancel(); } catch (e) {}
        try { st.reader.releaseLock(); } catch (e) {}
        try { await st.writer.close(); } catch (e) {}
        try { await st.port.close(); } catch (e) {}
    })();
});

WebSerialLink::WebSerialLink(QObject *parent) : SerialLink(parent), id_(nextId++) { links().insert(id_, this); }

WebSerialLink::~WebSerialLink() {
    links().remove(id_);
    kp_serial_close_js(id_);
}

void WebSerialLink::open() {
    if (state_ != State::Closed) return;
    state_ = State::Opening;
    error_.clear();
    kp_serial_open_js(id_, kEspressifVid);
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
            KP_LOGW("c5: Web Serial: %s", qUtf8Printable(error_));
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
