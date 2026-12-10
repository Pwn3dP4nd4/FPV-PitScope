// Reparto de receptores: que radio hace cada cosa cuando hay mas de una (el RTL8812BU y placas ESP32-C5 con el
// firmware ESPsoup). Sin Qt: la ventana pregunta y muestra.
//
// La regla:
//   - el video, con la radio elegida (videoOn); en Auto, el RTL8812BU y, si no esta, un C5 (manda el video
//     demodulado en el chip: en blanco y negro y de 48 pixeles por linea, src/c5_video.h). La ventana ve el de una
//     sola radio, y lo pide con esa (Request::keep);
//   - los analizadores (5,8 y 2,4 GHz), con el RTL8812BU si esta libre (mira el aire mas tiempo y reconoce el
//     digital) y si no con un C5; el usuario puede forzar uno (Prefer);
//   - el de 2,4 GHz, de momento solo con el RTL8812BU (canDo): el C5 ve la banda (las redes WiFi en sus canales, ELRS
//     como picos estrechos que saltan), pero elrs::analyse esta medido con el RTL y lo lee mal (medido: con un ELRS
//     en la mesa cada paquete enciende 9-19 MHz del paso y todo sale ocupado; sin el, pone las redes 5 MHz movidas);
//   - cada radio hace una cosa a la vez; con varias placas C5, cada tarea con la suya (pickBoard);
//   - lo que ya esta midiendo sigue en su radio (Request::keep): no se cambia de receptor a mitad de un analisis
//     sin decirlo (los dB de dos radios no se pueden mezclar);
//   - si no cabe todo, gana lo que va antes en la lista (la ventana decide el orden: el analisis que empieza va
//     antes que lo que ya esta en marcha, startOn; con un solo adaptador, como siempre);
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

// Como esta una radio para la ventana: no la hay (la web no tiene RTL; la demo, C5), cerrada (o no se pudo abrir),
// abriendose o abierta
enum class RadioState { None, Closed, Opening, Open };

// La radio del video: la elegida si esta abierta o abriendose (se la espera); en Auto, el RTL8812BU si esta abierto
// o abriendose (color y resolucion completa) y si no un C5. Si ninguna, el RTL (lo que se conecta); sin el, el C5
Receiver videoOn(RadioState rtl, RadioState c5, Prefer prefer);

// Con varias placas C5 (cada una su propio C5Backend), cual usa una tarea a la que le toca un C5: la suya (keep, su
// indice) si sigue arriba (abierta o abriendose) y libre; si no, la primera arriba y libre; sin libre, la primera
// arriba (lo que la usaba se para, como en startOn). -1: ninguna arriba
struct Board {
    bool up = false;
    bool busy = false;  // la usa otra tarea
};
int pickBoard(const std::vector<Board> &boards, int keep);

// Lo que puede hacer cada radio (la regla de arriba)
bool canDo(Receiver r, Task t);

// requests: lo que se pide, de mas a menos prioridad (cada tarea una vez); pinned: canales fijados
Plan assign(const Connected &connected, const std::vector<Request> &requests, int pinned);

// La radio para un analizador que empieza: va antes que lo que ya esta en marcha (running: el otro analizador con su
// radio en keep, el video), que sigue en la suya si puede; lo que no quepa, se para. None: no puede empezar
Receiver startOn(const Connected &connected, const Request &start, const std::vector<Request> &running);

}  // namespace receivers
