// Varias imagenes a la vez (Ver > Mosaico, src/main_window.cpp): como se reparte la zona del video. Con dos, pantalla
// dividida (lado a lado, o una encima de otra si la zona es alta); con mas, en mosaico. Sin Qt Widgets.
#pragma once
#include <QRect>
#include <QSize>
#include <QVector>

namespace mosaic {

// Las casillas de n imagenes en una zona de area (desde 0,0), en orden de lectura, separadas gap pixeles. Se eligen las
// columnas con las que cada imagen, a su forma (aspect: ancho / alto), se ve mas grande; la ultima fila, si no esta
// llena, centrada. Con una, toda la zona
QVector<QRect> cells(int n, QSize area, double aspect, int gap);

}  // namespace mosaic
