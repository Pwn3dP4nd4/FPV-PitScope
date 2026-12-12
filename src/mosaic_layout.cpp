#include "mosaic_layout.h"

#include <algorithm>

namespace mosaic {
namespace {

// el ancho al que se ve cada imagen con tantas columnas (y las filas que hagan falta)
double pictureWidth(int n, int cols, QSize area, double aspect, int gap) {
    const int rows = (n + cols - 1) / cols;
    const double cellW = double(area.width() - gap * (cols - 1)) / cols;
    const double cellH = double(area.height() - gap * (rows - 1)) / rows;
    return std::min(cellW, cellH * aspect);
}

// el tramo i de k en una longitud con su separacion: los bordes, redondeados sin perder pixeles al final
int edge(int i, int k, int length, int gap) { return i * (length + gap) / k; }

}  // namespace

QVector<QRect> cells(int n, QSize area, double aspect, int gap) {
    QVector<QRect> out;
    if (n <= 0) return out;
    int cols = 1;
    for (int c = 2; c <= n; ++c)
        if (pictureWidth(n, c, area, aspect, gap) > pictureWidth(n, cols, area, aspect, gap)) cols = c;
    const int rows = (n + cols - 1) / cols;
    const int w = area.width(), h = area.height();
    for (int i = 0; i < n; ++i) {
        const int row = i / cols, col = i % cols;
        const int inRow = std::min(cols, n - row * cols);
        const int shift = (cols - inRow) * (w + gap) / (2 * cols);  // la ultima fila, centrada
        const int x = edge(col, cols, w, gap), y = edge(row, rows, h, gap);
        out << QRect(x + shift, y, edge(col + 1, cols, w, gap) - gap - x, edge(row + 1, rows, h, gap) - gap - y);
    }
    return out;
}

}  // namespace mosaic
