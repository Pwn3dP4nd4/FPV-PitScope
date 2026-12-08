// Reparto de receptores: que radio hace cada cosa cuando hay mas de una (el RTL8812BU y placas ESP32-C5 con el
// firmware ESPsoup). Sin Qt: la ventana pregunta y muestra.
//
// La regla:
//   - el video, solo con el RTL8812BU (el C5 manda el video demodulado en el chip, sin calidad para verlo);
//   - los analizadores (5,8 y 2,4 GHz), con el RTL8812BU si esta libre (mira el aire mas tiempo y reconoce el
//     digital) y si no con un C5; el usuario puede forzar uno (Prefer);
//   - cada radio hace una cosa a la vez;
//   - lo que ya esta midiendo sigue en su radio (Request::keep): no se cambia de receptor a mitad de un analisis
//     sin decirlo (los dB de dos radios no se pueden mezclar);
//   - si no cabe todo, gana lo que va antes en la lista (la ventana decide el orden: hoy, el analisis antes que el
//     video, como con un solo adaptador);
//   - los C5 que sobran sacan las imagenes de los pilotos fijados, uno por canal.
#pragma once
#include <vector>

namespace receivers {

enum class Receiver { None, Rtl8812bu, Esp32c5 };
enum class Task { Video, Analyzer58, Analyzer24 };
enum class Prefer { Auto, Rtl8812bu, Esp32c5 };  // la opcion del usuario para un analizador; el video no la usa

struct Connected {
    bool rtl8812bu = false;
    int esp32c5 = 0;  // placas con firmware compatible
};

struct Request {
    Task task = Task::Video;
    Prefer prefer = Prefer::Auto;
    Receiver keep = Receiver::None;  // la radio con la que ya esta midiendo; None: empieza ahora
};

struct Plan {
    std::vector<Receiver> receivers;  // uno por peticion, en su orden; None: ahora no se puede
    int shotC5 = 0;                   // C5 libres para las imagenes de los pilotos fijados (como mucho, uno por canal)
};

// requests: lo que se pide, de mas a menos prioridad (cada tarea una vez); pinned: canales fijados
Plan assign(const Connected &connected, const std::vector<Request> &requests, int pinned);

}  // namespace receivers
