// Amplia o reduce una imagen suavizando (bilineal), como QPainter::SmoothPixmapTransform, pero deprisa tambien en el
// navegador: alli Qt lo hace sin SIMD y costaba 27-44 ms por imagen (medido, 919x867)
#pragma once
#include <QImage>
#include <QRectF>
#include <QSize>

// src: el trozo de img que se ve, en sus puntos. img, de 32 bits por punto; la salida, en el mismo formato
QImage smoothScaled(const QImage &img, const QRectF &src, QSize out);
