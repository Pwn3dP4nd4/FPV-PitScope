#pragma once
// Como se muestran las redes WiFi detectadas en los dos analizadores (5,8 y 2,4 GHz): el mismo texto en las graficas,
// las listas y los consejos
#include <QFontMetricsF>
#include <QPainter>
#include <QString>

#include <algorithm>
#include <cmath>
#include <vector>

#include "wifi_scanner.h"

// "149 (Casa_5G)": el canal, o los canales, y entre parentesis las redes que ve ahi la tarjeta del equipo (centros en
// MHz); sin nombres, solo el canal. Los nombres son de cualquiera: donde se admita HTML, hay que escaparlo
inline QString withWifiNames(const QString &channels, const WifiScanner *s, double firstMhz, double lastMhz) {
    const QString n = s ? s->names(firstMhz, lastMhz) : QString();
    return n.isEmpty() ? channels : QStringLiteral("%1 (%2)").arg(channels, n);
}

struct WifiLabel {
    double x;  // centro, en px
    QString text;
};

// Las etiquetas de las redes en una grafica, en una fila (de y a y + h), cada una centrada en la suya y sin pisar a la
// de al lado (medido: con nombres son largas; dos grupos a 125 px se montaban)
inline void drawWifiLabels(QPainter &p, std::vector<WifiLabel> labels, double maxWidth, double y, double h) {
    std::sort(labels.begin(), labels.end(), [](const WifiLabel &a, const WifiLabel &b) { return a.x < b.x; });
    const QFontMetricsF fm(p.font());
    std::vector<double> centers, needs;
    for (const WifiLabel &l : labels) {
        centers.push_back(l.x);
        // con decimales y hacia arriba: al ancho entero de horizontalAdvance, elidedText recorta "WiFi 153" a
        // "WiFi 1..." (medido con el adaptador; y en 1042-1198 de 2124 etiquetas con 4 fuentes)
        needs.push_back(std::ceil(fm.horizontalAdvance(l.text)));
    }
    const std::vector<double> widths = wifinames::label_widths(centers, needs, maxWidth, 6);
    for (size_t i = 0; i < labels.size(); i++)
        p.drawText(QRectF(centers[i] - widths[i] / 2, y, widths[i], h), Qt::AlignCenter,
                   fm.elidedText(labels[i].text, Qt::ElideRight, widths[i]));
}
