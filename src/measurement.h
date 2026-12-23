#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QString>

#include <vector>

#include "backend.h"
#include "channel_advisor.h"
#include "receivers.h"

// Una medida del analizador de 5,8 GHz para compartirla (boton Share report): lo medido, con que y lo que dijo la app,
// en un solo JSON. Con medidas de otros VTX y receptores se ajustan los umbrales y salen casos de prueba.
// Se publica: aqui no caben nombres de pilotos ni de redes WiFi (los canales fijados, sin piloto; las redes, por su
// canal).
namespace measurement {

struct Measurement {
    QDateTime when;
    QString version, os;
    receivers::Receiver receiver = receivers::Receiver::None;
    QString radio;  // Backend::name(): "demo", una medida que no es real
    advisor::Region region = advisor::Region::Eu;
    int memorySweeps = 0;               // barridos de la media
    SurveyData data;                    // tal cual: con la senal de los mios
    QStringList mine;                   // Pilot::airId de los del usuario
    std::vector<advisor::Candidate> pinned;
    std::vector<advisor::Wifi> wifi;    // las que recuerda el analisis
    std::vector<advisor::Pick> picks;   // lo recomendado
};

// Al cambiar o quitar un campo, subir kFormatVersion (anadir uno no hace falta)
constexpr int kFormatVersion = 1;
QByteArray toJson(const Measurement &m);

}  // namespace measurement
