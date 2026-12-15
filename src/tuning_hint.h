#pragma once
#include <QtGlobal>

#include <optional>

// Aviso de que el VTX no esta donde se ha sintonizado: al volver al ultimo canal o elegir uno a mano se sintoniza su
// frecuencia nominal, y hay canales a 5-6 MHz que enganchan igual (F4 5800, A4 5805, R5 5806). A 20 MS/s el filtro
// de la radio deja pasar +-9,2 MHz: desplazado, lo que cae en su borde se pierde. Medido con senales sinteticas
// (NTSC y PAL): con 2 MHz apenas se nota; con -3 y 8 dB de CNR se pierde entre el 6 y el 100 % de las imagenes (bien
// sintonizado, ninguna); con +5, hasta un 27 % del color. Solo avisa: sintonizar por su cuenta cortaria la imagen en
// vuelo si se equivoca.
namespace tuning {

// Lo que se lee en cada consulta a la radio, viendo un canal
struct Reading {
    qint64 atMs = 0;              // cuando (reloj monotono)
    double watchMHz = 0;          // la frecuencia sintonizada
    std::optional<double> offMHz;  // cuanto por encima esta el VTX (RadioStatus::offMHz); sin imagen enganchada, nada
};

// Sale tras kHoldMs seguidos de lecturas a kShowMHz o mas, siempre del mismo lado. Una sola lectura no basta: los
// niveles de algunos VTX saltan con la imagen (una luz que parpadea) y parecen desplazados por momentos. Medido bien
// sintonizado: de -0,6 a +1,6 MHz.
constexpr double kShowMHz = 3;
constexpr double kHideMHz = 2.5;   // puesto, sigue hasta bajar de aqui: si no, pareceria alrededor de kShowMHz
constexpr qint64 kHoldMs = 5000;
constexpr qint64 kMaxGapMs = 1500;  // mas tiempo sin lecturas (cada 250 ms) no cuenta como seguido

class Hint {
public:
    // Una lectura mas. Con aviso, donde parece estar el VTX (MHz): la media de las lecturas seguidas.
    std::optional<double> update(const Reading &r);
    // El usuario quita el aviso: no vuelve mientras siga en esa frecuencia
    void ignore();

private:
    struct Run {  // lecturas desplazadas seguidas, del mismo lado
        qint64 firstMs = 0, lastMs = 0;
        int n = 0;
        double sum = 0;
        bool shown = false;
    };
    bool continues(const Reading &r) const;

    double watchMHz_ = 0;
    bool ignored_ = false;  // en watchMHz_
    Run run_;
};

}  // namespace tuning
