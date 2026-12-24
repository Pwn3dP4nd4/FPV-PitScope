#pragma once
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVector>

#include <variant>

#include "race_chart.h"

// Pasar a PDF (A4) un documento hecho con el HTML sencillo que entiende QTextDocument, con sus figuras dentro: las
// graficas, como trazos (se amplian sin pixeles), y las fotos. Lo usa el informe de la carrera (racereport::pdf).
namespace paper {

// lo que cabe a lo ancho, en px de 1/96" (A4 menos los margenes): las graficas se hacen de este ancho
constexpr double kWidth = 680;

using Figure = std::variant<racechart::Scene, QImage>;

struct Document {
    QString title;  // el del PDF y el del pie de cada pagina
    QString css, body;
    QVector<Figure> figures;  // la N, donde el HTML dice figureTag(N, ...)
};

// la figura n, de este tamano (px)
QString figureTag(int n, QSizeF size);

QByteArray pdf(const Document &d);

}  // namespace paper
