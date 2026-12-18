#pragma once
#include <QSize>

// Como se colocan las ventanas segun el sitio que hay: un ordenador (o una tablet), o un movil en vertical o en
// horizontal. En un movil, la ventana es la pagina del navegador.
enum class ScreenShape { Desktop, Portrait, Landscape };

// mas estrecha que esto, un movil en vertical (360-430 px): no cabe ningun panel al lado de la grafica o la imagen
inline constexpr int kPortraitWidth = 600;
// o mas baja: un movil en horizontal (~350-430 px de alto con la barra del navegador). Una tablet en horizontal
// (768) sigue como un ordenador
inline constexpr int kLandscapeHeight = 500;

inline ScreenShape screenShape(QSize s) {
    if (s.width() < kPortraitWidth) return ScreenShape::Portrait;
    if (s.height() < kLandscapeHeight) return ScreenShape::Landscape;
    return ScreenShape::Desktop;
}
