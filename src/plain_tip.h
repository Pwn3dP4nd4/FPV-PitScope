#pragma once
#include <QString>
#include <QTextDocument>

// Un aviso emergente con texto que no es de la app (nombres de pilotos, de RotorHazard o de un informe abierto): Qt
// lo tomaria por HTML si lo parece ("<b>Ana</b>", una imagen de un fichero)
inline QString plainTip(const QString &text) {
    return Qt::mightBeRichText(text) ? QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped()) : text;
}
