#pragma once
#include <QScreen>
#include <QSize>
#include <QWidget>

#include <algorithm>

// Como se colocan las ventanas segun el sitio que hay: un ordenador (o una tablet), o un movil en vertical o en
// horizontal. En un movil, la ventana es la pagina del navegador.
enum class ScreenShape { Desktop, Portrait, Landscape };

// mas estrecha que esto, un movil en vertical (360-430 px): no cabe ningun panel al lado de la grafica o la imagen
inline constexpr int kPortraitWidth = 600;
// o mas baja: un movil en horizontal (~350-430 px de alto con la barra del navegador). Una tablet en horizontal
// (768) sigue como un ordenador
inline constexpr int kLandscapeHeight = 500;

// La pagina en la que se abre una ventana: la de fuera de todo (en la web, la pagina del navegador), nunca mas que la
// pantalla (la ventana puede pedir mas alto del que hay)
inline QSize pageOf(const QWidget *w) {
    while (w->parentWidget()) w = w->parentWidget();
    return w->size().boundedTo(w->screen()->availableSize());
}

inline ScreenShape screenShape(QSize s) {
    if (s.width() < kPortraitWidth) return ScreenShape::Portrait;
    if (s.height() < kLandscapeHeight) return ScreenShape::Landscape;
    return ScreenShape::Desktop;
}

// Como se abre una ventana (un dialogo) que querria medir want, sobre parent: en un movil, a pantalla completa (una
// ventana flotante encima de la pagina parece rara); en un ordenador, de ese tamano sin pasar de la pagina, con sitio
// para su marco y su barra de titulo. Sin parent (pruebas), de ese tamano
inline void placeDialog(QWidget *dialog, const QWidget *parent, QSize want) {
    const QSize page = parent ? pageOf(parent) : want + QSize(16, 64);
    if (screenShape(page) != ScreenShape::Desktop) dialog->setWindowState(Qt::WindowFullScreen);
    else dialog->resize(std::min(want.width(), page.width() - 16), std::min(want.height(), page.height() - 64));
}
