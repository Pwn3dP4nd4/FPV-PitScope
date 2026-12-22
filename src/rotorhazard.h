#pragma once
// RotorHazard: seguir su manga y su carrera con el plugin fpvpitscope-rotorhazard
// (https://github.com/Pwn3dP4nd4/fpvpitscope-rotorhazard), que sirve su estado en GET /fpvpitscope/state. Sin widgets
// ni red: aqui se lee ese JSON (parse, donde entra; dentro solo circula un State valido), se pasan sus puestos a
// canales fijados con el nombre de cada piloto (lineupOf) y se decide cuando empieza y para la carrera (raceCommand).
#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>
#include <vector>

#include "heats.h"

namespace advisor {
struct Candidate;
}

namespace rotorhazard {

// La version del formato que entiende esta app: el plugin la sube si un campo cambia de sentido o desaparece
constexpr int kFormat = 1;
constexpr int kDefaultPort = 5000;  // el de RotorHazard (GENERAL/HTTP_PORT)
constexpr const char *kSettingsKey = "rotorhazard/address";  // como se escribio (baseUrl al usarla); vacia: no se usa

enum class Status { Ready, Staging, Racing, Done };  // los de RotorHazard (RaceStatus)

// un paso por meta de los que cuentan (sin los borrados), con el reloj de su carrera
struct Lap {
    int number = 0;    // el que muestra RotorHazard; 0: el primer paso, que cierra la salida y no una vuelta
    double atS = 0;    // cuando
    double timeS = 0;  // lo que tardo desde el paso anterior (o desde la salida)
};
// un nodo receptor de RotorHazard y el piloto que tiene en la manga
struct Seat {
    QString pilot;    // su callsign (o su nombre si no tiene); vacio: puesto libre
    double mhz = 0;   // 0: nodo apagado
    QString band;     // la de RotorHazard ("R"), vacia si la frecuencia no es de ninguna banda
    int channel = 0;  // 1-8, 0 sin banda
    QVector<Lap> laps{};
};
struct State {
    int heatId = 0;  // 0: en practica, sin manga
    QString heatName;
    Status status = Status::Ready;
    QVector<Seat> seats;
    QString plugin;  // version del plugin
    // el reloj de su carrera al contestar, en marcha o acabada y sin guardar; nada sin carrera, o si el plugin (0.1.0)
    // o RotorHazard no dan las vueltas
    std::optional<double> elapsedS;
};

enum class Problem { None, NotState, OtherFormat };
struct Reply {
    Problem problem = Problem::NotState;
    int format = 0;  // el que dice la respuesta (para avisar si es otro)
    State state;     // solo vale si problem es None
};
Reply parse(const QByteArray &json);
// Por que no sirve lo que ha contestado y que hacer; vacio si sirve
QString problemText(const Reply &r);
// No ha contestado (why: el error de la red)
QString noAnswerText(const QString &why);

// Lo que se escribe ("192.168.1.50", "http://timer.local:8080/") como "http://host:puerto"; vacia si no vale
QString baseUrl(const QString &typed);
QString stateUrl(const QString &base);

// Los puestos con piloto, como los huecos de una manga (heats::Slot, en lineup), en su orden: el canal de PitScope en
// su frecuencia (si hay dos, el nombre que da RotorHazard) y el piloto por su nombre, sin mirar mayusculas; el que no
// esta se da de alta en el roster. skipped: los pilotos que no se pueden fijar (nodo apagado, fuera de los canales o
// en el mismo canal que otro de la manga). En practica (sin manga), las frecuencias de los nodos encendidos, sin piloto
// y sin repetir; skipped: las que no son de ningun canal ("5600 MHz")
struct Lineup {
    QVector<heats::Slot> lineup;
    QVector<int> seats;  // de que puesto (State::seats) es cada hueco de lineup
    QStringList skipped;
};
Lineup lineupOf(heats::Roster &roster, const State &s, const std::vector<advisor::Candidate> &channels);

enum class RaceCmd { None, Start, Stop };
// Empezar al pasar a "en carrera" (no en la cuenta atras: puede cancelarse); parar al dejar de estarlo (acabada o
// descartada)
RaceCmd raceCommand(Status was, Status now);

}  // namespace rotorhazard

Q_DECLARE_METATYPE(rotorhazard::Reply)
