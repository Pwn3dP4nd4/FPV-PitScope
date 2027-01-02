#include "smooth_scale.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
// De que dos puntos sale cada uno, y cuanto lleva del segundo (de 256)
struct Mix {
    int a = 0, b = 0;
    uint16_t w = 0;
};

std::vector<Mix> mixes(double from, double length, int out, int limit) {
    std::vector<Mix> m(static_cast<size_t>(out));
    for (int i = 0; i < out; ++i) {
        const double at = std::clamp(from + (i + 0.5) * length / out - 0.5, 0.0, limit - 1.0);  // de centro a centro
        const int a = int(at);
        m[size_t(i)] = {a, std::min(a + 1, limit - 1), uint16_t(std::lround((at - a) * 256))};
    }
    return m;
}

void mixRow(const uchar *src, const std::vector<Mix> &xs, uint8_t *to) {
    for (const Mix &m : xs) {
        const uchar *a = src + m.a * 4, *b = src + m.b * 4;
        for (int c = 0; c < 4; ++c) to[c] = uint8_t((a[c] * (256 - m.w) + b[c] * m.w + 128) >> 8);
        to += 4;
    }
}

// en 16 bits (255 x 256 + 128 cabe), para que el compilador lo haga de 8 en 8
void mixRows(const uint8_t *a, const uint8_t *b, uint16_t w, uchar *to, int n) {
    const uint16_t v = uint16_t(256 - w);
    for (int i = 0; i < n; ++i) to[i] = uint8_t(uint16_t(a[i] * v + b[i] * w + 128) >> 8);
}
}  // namespace

QImage smoothScaled(const QImage &img, const QRectF &src, QSize out) {
    if (img.isNull() || img.depth() != 32 || out.isEmpty()) return {};
    QImage to(out, img.format());
    if (to.isNull()) return {};
    const auto xs = mixes(src.x(), src.width(), out.width(), img.width());
    const auto ys = mixes(src.y(), src.height(), out.height(), img.height());
    const int n = out.width() * 4;
    // las dos filas de la imagen que se mezclan, ya a lo ancho: al ampliar valen para varias de la salida
    std::vector<uint8_t> rows[2] = {std::vector<uint8_t>(size_t(n)), std::vector<uint8_t>(size_t(n))};
    int have[2] = {-1, -1};
    const auto row = [&](int y) {  // las pares en una y las impares en la otra: dos seguidas no se pisan
        const int k = y & 1;
        if (have[k] != y) mixRow(img.constScanLine(y), xs, rows[k].data()), have[k] = y;
        return rows[k].data();
    };
    for (int y = 0; y < out.height(); ++y) {
        const Mix &m = ys[size_t(y)];
        mixRows(row(m.a), row(m.b), m.w, to.scanLine(y), n);
    }
    return to;
}
