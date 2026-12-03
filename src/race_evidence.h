// Prueba visual del video flojo de cada piloto en una carrera: una imagen por empeoramiento. Su video empeora
// (race::Look::Bad) y empieza un episodio; mientras dura se queda la imagen de su peor momento (la nota mas baja,
// ChannelHealth::now_db) y no se guarda ninguna mas hasta que se recupera (Look::Good) y vuelve a empeorar. Entre
// medias (Look::Fair, o sin medir) el episodio sigue abierto.
//
// Las imagenes salen de la comprobacion de video del analizador (src/radio/radio.cpp, solo analogico), que no se
// hace en todos los barridos: un episodio puede no tener aun imagen; entonces se queda la primera que llegue en el,
// aunque sea de un momento algo mejor (Fair), y la cambia otra peor. Un corte (su piloto no se ve) no da imagen.
//
// Sin Qt: guarda el numero de episodio; quien tiene las imagenes (src/channel_analyzer.cpp) las guarda por episodio.
// test/race_monitor_test.cpp lo prueba.
#pragma once
#include <vector>

#include "race_monitor.h"

namespace race {

class Evidence {
   public:
    // Empieza una carrera con estos pilotos (uno por canal fijado): ningun episodio
    void start(size_t pilots);
    // El piloto se ha cambiado de canal: su episodio (si habia uno) se cierra; el siguiente empeoramiento, en el
    // canal nuevo, es otro
    void moved(int i);
    // Un barrido del piloto i: como se ha visto (look, nota db: ChannelHealth::now y now_db) y si hay una imagen
    // nueva de este barrido. Devuelve el episodio (0, 1...) al que guardar esa imagen, en lugar de la que tuviera, o
    // -1 si no se guarda
    int sweep(int i, Look look, float db, bool image);
    // Las imagenes guardadas ya no estan (se ha limpiado el historial): en un episodio abierto, la siguiente imagen
    // vuelve a guardarse como si fuera la primera
    void forgetImages();
    // episodios que ha tenido el piloto i (el abierto incluido)
    int episodes(int i) const;
    // el piloto i esta en un empeoramiento
    bool open(int i) const;

   private:
    struct Pilot {
        int episodes = 0;
        bool open = false;
        bool has_image = false;  // el episodio abierto ya tiene imagen
        float worst_db = 0;      // la nota de esa imagen
        bool fair = false;       // esa imagen es de un momento Fair (la primera que llego): la cambia una Bad
    };
    std::vector<Pilot> pilots_;
};

}  // namespace race
