#pragma once
#include "radio.h"

// Como usa esta app fpv::Radio, en el escritorio (src/radio_backend.cpp) y en el navegador (web/radio/radio_web.cpp)
inline void setupRadio(fpv::Radio &radio) {
    // senales digitales (src/kp_ext/digital_scan.h) siempre al escanear: HDZero se lista siempre y las demas en
    // el modo experimental (MainWindow::listed). Un escaneo nunca se queda viendo una digital (no tiene imagen).
    radio.set_digital_scan(true);
    // Video analogico: todas las mejoras de fpvDROID que en su app van activas de serie (PictureOpts, video.h):
    // filtro peine (detalle sin arcoiris), lineas intermedias suaves, lineas rotas por interferencias con la
    // imagen anterior (hasta dos imagenes seguidas), negro y blanco segun la camara, y menos grano en las zonas lisas
    radio.set_picture({.comb = true, .smooth_lines = true, .hold_frames = 2, .auto_levels = true,
                       .noise_filter = true});
}
