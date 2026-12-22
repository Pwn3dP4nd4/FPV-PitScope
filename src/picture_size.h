#pragma once

// De que sistema es una imagen, por su alto: el analogico da 480-576 lineas y HDZero (src/radio/hdz_watch.h), 720 o
// 1080, o 536 en sus modos 540p
inline bool isHdzeroPicture(int height) { return height == 536 || height >= 700; }
