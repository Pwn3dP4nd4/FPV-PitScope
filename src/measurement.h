#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QUrl>

#include <vector>

#include "backend.h"
#include "channel_advisor.h"
#include "receivers.h"

// Una medida del analizador de 5,8 GHz para compartirla (Export... > Share measurement...): lo medido,
// con que y lo que dijo la app, en un solo JSON. Con medidas de otros VTX y receptores se ajustan los umbrales y salen
// casos de prueba.
// Se publica: aqui no caben nombres de pilotos ni de redes WiFi (los canales fijados, sin piloto; las redes, por su
// canal).
namespace measurement {

struct Measurement {
    QDateTime when;  // la del ultimo barrido recibido, no la de guardar: parado, puede ser mucho despues
    QString version;
    QString platform;  // platformName()
    QString os;        // el sistema, con su version; en la web, lo que deje ver el navegador
    receivers::Receiver receiver = receivers::Receiver::None;
    bool demo = false;  // modo demostracion: no es una medida real, y su receptor sale como RTL8812BU
    advisor::Region region = advisor::Region::Eu;
    int memoryS = 0;                    // segundos de la media
    SurveyData data;                    // tal cual: con la senal de los mios
    QStringList mine;                   // Pilot::airId de los del usuario
    std::vector<advisor::Candidate> pinned;
    std::vector<advisor::Wifi> wifi;    // las que recuerda el analisis
    std::vector<advisor::Pick> picks;   // lo recomendado
};

// Al cambiar o quitar un campo, subir kFormatVersion (anadir uno no hace falta). La 1 llevaba en when la hora de
// guardar, y radio; la 2, memory_sweeps (barridos) en lugar de memory_s
constexpr int kFormatVersion = 3;
QByteArray toJson(const Measurement &m);
// Que version de la app es esta: "windows", "linux" o "web" (un fallo puede ser solo de una)
QString platformName();

// El formulario Measurement de GitHub (.github/ISSUE_TEMPLATE/measurement.yml: los campos, por su id) con lo que se
// sabe seguro: el receptor y los canales fijados. Lo detectado no se pone: el formulario pregunta que habia de verdad,
// y con la respuesta ya escrita no se sabria si la app acerto. El fichero no puede ir en el enlace
QUrl formUrl(const Measurement &m);

}  // namespace measurement
