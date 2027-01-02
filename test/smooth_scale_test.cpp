// smoothScaled (src/smooth_scale.h) contra lo que pinta Qt suavizando, que es lo que se ve en el escritorio.
//   smooth_scale_test        todos los casos; sale con 1 si alguno falla. --time: lo que tarda cada uno
#include <QElapsedTimer>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "smooth_scale.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// como un campo del video: degradados, rayas finas y letras de bordes duros
QImage picture() {
    QImage img(720, 484, QImage::Format_RGBX8888);
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            img.setPixelColor(x, y, QColor((x / 24 + y / 16) % 2 ? 230 : 20, x * 255 / 719, y * 255 / 483));
    return img;
}

QImage byQt(const QImage &img, const QRectF &src, QSize out, bool smooth) {
    QImage to(out, QImage::Format_RGBX8888);
    QPainter p(&to);
    p.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
    p.drawImage(QRectF(to.rect()), img, src);
    return to;
}

double apart(const QImage &a, const QImage &b) {  // de media, por color
    double sum = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width() * 4; ++x) sum += std::abs(a.constScanLine(y)[x] - b.constScanLine(y)[x]);
    return sum / (a.width() * a.height() * 3.0);
}

void likeQt() {
    const QImage img = picture();
    const QRectF cropped = QRectF(img.rect()).adjusted(14.4, 9.7, -14.4, -9.7);  // el sobrebarrido
    for (const QSize out : {QSize(919, 689), QSize(1440, 1080), QSize(720, 540), QSize(373, 280)}) {
        const QImage got = smoothScaled(img, cropped, out);
        const std::string size = std::to_string(out.width()) + " x " + std::to_string(out.height());
        if (got.size() != out || got.format() != img.format()) {
            check(false, size + ": su tamano y su formato");
            continue;
        }
        const double mine = apart(got, byQt(img, cropped, out, true)), hard = apart(byQt(img, cropped, out, false),
                                                                                   byQt(img, cropped, out, true));
        check(mine < 0.6 && mine < hard / 3, size + ": como Qt suavizando (se aparta " + std::to_string(mine) +
                                                 "; sin suavizar, " + std::to_string(hard) + ")");
    }
}

void edges() {
    const QImage img = picture();
    check(smoothScaled(img, img.rect(), img.size()) == img, "al mismo tamano: igual");
    QImage one(1, 1, QImage::Format_RGBX8888);
    one.fill(QColor(10, 200, 90));
    const QImage big = smoothScaled(one, one.rect(), QSize(5, 3));
    check(big.size() == QSize(5, 3) && big.pixelColor(4, 2) == QColor(10, 200, 90), "de un punto: todo de su color");
    check(smoothScaled(img, img.rect(), QSize(0, 10)).isNull() && smoothScaled({}, {}, QSize(5, 5)).isNull(),
          "sin sitio o sin imagen: nada");
}

void time() {
    const QImage img = picture();
    for (const QSize out : {QSize(919, 689), QSize(1440, 1080)}) {
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 50; ++i) smoothScaled(img, img.rect(), out);
        const double mine = t.restart() / 50.0;
        for (int i = 0; i < 50; ++i) byQt(img, img.rect(), out, true);
        std::printf("%d x %d: %.1f ms; Qt, %.1f ms\n", out.width(), out.height(), mine, t.elapsed() / 50.0);
    }
}
}  // namespace

int main(int argc, char **argv) {
    likeQt();
    edges();
    if (argc > 1 && std::string(argv[1]) == "--time") time();
    std::printf(failures ? "\n%d FALLO(S)\n" : "\nOK\n", failures);
    return failures ? 1 : 0;
}
