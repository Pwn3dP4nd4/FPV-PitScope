#include "web_save.h"

#include <cstring>

#include <emscripten.h>

// Los textos, como bytes UTF-8 con su largo (sin depender de las funciones de cadenas de Emscripten)
EM_JS(void, kp_page_save_js, (const char *data, int n, const char *name, int nameLen, const char *type, int typeLen), {
    const text = (p, l) => new TextDecoder().decode(HEAPU8.slice(p, p + l));
    window.pitscopeSave(HEAPU8.slice(data, data + n), text(name, nameLen), text(type, typeLen));
});

void webSave(const QByteArray &bytes, const QString &name, const char *type) {
    const QByteArray n = name.toUtf8();
    kp_page_save_js(bytes.constData(), int(bytes.size()), n.constData(), int(n.size()), type, int(std::strlen(type)));
}
