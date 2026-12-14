// Icono de la version web al instalarla en Android (web/manifest.webmanifest). Android recorta el icono con la forma
// del lanzador; uno sin purpose "maskable" lo encoge y lo pone sobre un fondo blanco (el "borde blanco" que se veia).
// Comprueba lo que vera el lanzador: que haya un icono maskable de al menos 512 px, que llene todo el cuadrado (sin
// transparencias, ni en las esquinas) y que el dibujo quepa en la zona segura (el circulo del 80 % del centro: fuera
// de el, el fondo liso). Lee el manifiesto y los PNG de assets/icons (scripts/package-web.sh los copia a icons/).
//   web_icon_test        sale con 1 si algo falla
#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <cstdio>
#include <string>

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-64s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

QJsonObject maskableIcon() {
    QFile f(QStringLiteral(KP_SOURCE_DIR "/web/manifest.webmanifest"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const auto &v : QJsonDocument::fromJson(f.readAll()).object().value("icons").toArray())
        if (v.toObject().value("purpose").toString().split(' ').contains("maskable")) return v.toObject();
    return {};
}

int step(const QColor &a, const QColor &b) {
    return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue());
}

// el dibujo cabe en la zona segura: fuera del circulo del 80 % solo hay fondo, un degradado suave (de un pixel al de
// al lado cambia 1 o 2 por canal); cualquier trazo del dibujo deja un salto mucho mayor
bool outsideSafeZoneIsBackground(const QImage &img) {
    const double c = (img.width() - 1) / 2.0, r = 0.4 * img.width();
    for (int y = 1; y < img.height(); y++)
        for (int x = 1; x < img.width(); x++) {
            if (std::hypot(x - c, y - c) <= r) continue;
            const QColor p = img.pixelColor(x, y);
            if (step(p, img.pixelColor(x - 1, y)) > 6 || step(p, img.pixelColor(x, y - 1)) > 6) return false;
        }
    return true;
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);  // sin pantalla: leer PNG no la necesita (en la CI de Linux no hay)
    const QJsonObject icon = maskableIcon();
    check(!icon.isEmpty(), "el manifiesto tiene un icono maskable");
    const QString src = icon.value("src").toString();
    const QImage img(QStringLiteral(KP_SOURCE_DIR "/assets/") + src);
    check(src.startsWith("icons/") && !img.isNull(), "su PNG esta en assets/icons");
    check(img.width() >= 512 && img.width() == img.height(), "cuadrado de al menos 512 px");
    check(icon.value("sizes").toString() == QStringLiteral("%1x%1").arg(img.width()), "sizes dice su tamano");
    bool opaque = !img.isNull();
    for (int y = 0; opaque && y < img.height(); y++)
        for (int x = 0; opaque && x < img.width(); x++) opaque = img.pixelColor(x, y).alpha() == 255;
    check(opaque, "llena el cuadrado (sin transparencias)");
    check(!img.isNull() && outsideSafeZoneIsBackground(img), "el dibujo cabe en la zona segura");
    return failures ? 1 : 0;
}
