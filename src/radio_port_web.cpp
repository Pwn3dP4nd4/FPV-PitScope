#include "radio_port_web.h"

#include <emscripten.h>

namespace {
WebRadioPort *g_port = nullptr;  // el JavaScript avisa a este; destruido, a ninguno
}

// Lo que manda el JavaScript: pide sitio, copia y avisa (como src/serial_link_web.cpp)
extern "C" {
EMSCRIPTEN_KEEPALIVE char *kp_radio_text(int n) {
    if (!g_port) return nullptr;
    g_port->text.resize(n);
    return g_port->text.data();
}

EMSCRIPTEN_KEEPALIVE uchar *kp_radio_image(int width, int height) {
    if (!g_port) return nullptr;
    g_port->image = QImage(width, height, QImage::Format_RGBX8888);
    return g_port->image.bits();
}

EMSCRIPTEN_KEEPALIVE void kp_radio_opened(int result) {
    if (g_port) emit g_port->openFinished(static_cast<RadioPort::Open>(result), QString::fromUtf8(g_port->text));
}

EMSCRIPTEN_KEEPALIVE void kp_radio_stage(int stage) {
    if (g_port) emit g_port->stage(static_cast<RadioPort::Stage>(stage));
}

EMSCRIPTEN_KEEPALIVE void kp_radio_event() {
    if (g_port) emit g_port->event(g_port->text);
}

EMSCRIPTEN_KEEPALIVE void kp_radio_picture(bool shot, double mhz, double snrDb) {
    if (!g_port) return;
    emit g_port->picture(shot ? RadioPort::Picture::Shot : RadioPort::Picture::Video, g_port->image, mhz, snrDb);
}

EMSCRIPTEN_KEEPALIVE void kp_radio_plugged() {
    if (g_port) emit g_port->plugged();
}
}

EM_JS(void, kp_radio_init_js, (), {
    const text = (s) => {
        const bytes = new TextEncoder().encode(s);
        const p = _kp_radio_text(bytes.length);
        if (p) HEAPU8.set(bytes, p);
    };
    kpRadio.init({
        opened: (result, why) => { text(why); _kp_radio_opened(result); },
        stage: (s) => _kp_radio_stage(s),
        event: (json) => { text(json); _kp_radio_event(); },
        picture: (p) => {
            const at = _kp_radio_image(p.width, p.height);
            if (!at) return;
            HEAPU8.set(p.pixels, at);
            _kp_radio_picture(p.shot, p.mhz, p.snr);
        },
        plugged: () => _kp_radio_plugged(),
    });
});

EM_JS(void, kp_radio_open_js, (bool mayAsk), { kpRadio.open(!!mayAsk); });

EM_JS(void, kp_radio_close_js, (), { kpRadio.close(); });

EM_JS(void, kp_radio_send_js, (const char *command), { kpRadio.send(UTF8ToString(command)); });

WebRadioPort::WebRadioPort(QObject *parent) : RadioPort(parent) {
    g_port = this;
    kp_radio_init_js();
}

WebRadioPort::~WebRadioPort() {
    g_port = nullptr;
    kp_radio_close_js();
}

void WebRadioPort::open(bool mayAsk) { kp_radio_open_js(mayAsk); }
void WebRadioPort::close() { kp_radio_close_js(); }
void WebRadioPort::send(const QByteArray &command) { kp_radio_send_js(command.constData()); }
