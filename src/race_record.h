#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

#include "race_monitor.h"

// Lo que se apunta de las carreras de una ventana del analizador, sin widgets: los eventos, los pilotos y las
// carreras. Lo muestra el Historial (src/race_history.h) y lo escribe el informe (src/race_report.h).
namespace racerec {

// Problem: su canal tiene un problema (en carrera). Move: al parar, a que canal cambiarlo para la carrera siguiente;
// Applied: se ha aplicado (con la carrera parada).
// Start: empieza una carrera (o vuelve a empezar con otros fijados): se marca en la vista cronologica.
// Shot: su video ha empeorado; lleva la imagen de su peor momento (RaceHistory::addShot). Lost: un corte
// (racerec::dropouts), apuntado al volver a ver a su piloto (RaceHistory::addSweep)
enum class Ev { Info, Start, Ok, Warn, Problem, Move, Applied, Summary, Shot, Lost };
// de un vistazo, por piloto: graves (su canal le da problemas), avisos (video flojo que no
// es del canal, una senal que no se va, un corte), cambios de canal (para la carrera siguiente, y si se aplican) e
// informacion (OK, empezar, parar, resumen)
enum class Cat { Serious, Warning, Change, Info };
Cat category(Ev k);

struct Event {
    QDateTime when;
    double raceS = 0;  // s desde que empezo el seguimiento
    int sweep = 0;
    Ev kind = Ev::Info;
    QString channel, what, detail;
    QString to;      // Move: el canal al que cambiarlo para la carrera siguiente; Applied: el que se ha fijado
    QString stats;   // como iba su piloto en ese momento (RaceHistory::healthText): aparte, para que el informe no
                     // repita en cada fila lo que ya dice arriba de cada piloto
    int race = 0;    // numero de carrera (Race::no), 0 = fuera de ninguna
    int pilot = -1;  // indice del piloto en esa carrera; -1 = de toda la carrera
    // Shot: el empeoramiento (race::Evidence), su imagen en JPEG (640 px, ~60 KB; tal cual, ~1,4 MB) y en
    // pequeno para las listas
    int episode = -1;
    QByteArray jpeg;
    QImage thumb;
    double fromS = -1;  // Lost: desde cuando no se le ve (racerec::Gap::fromS); su final es raceS
};
// un barrido de un piloto durante la carrera (RaceHistory::addSweep), para la grafica de SNR del informe
struct Sample {
    double raceS = 0;       // s desde que empezo el seguimiento
    bool seen = false;      // se ha visto a su piloto (si no: un corte, o aun no ha salido o ya ha aterrizado)
    bool measured = false;  // y se ha medido su SNR en este barrido (si no, snr no vale)
    float snr = 0;          // dB
    bool intruder = false;  // una senal ajena encima de su canal (video flojo aunque la SNR sea buena)
};
// su video llego bien en este barrido: ni flojo ni con otro encima (solo vale si x.measured)
inline bool goodVideo(const Sample &x) { return x.snr >= race::kLowSnrDb && !x.intruder; }
// una vuelta segun el cronometrador (RotorHazard): va del paso por meta anterior a este
struct Lap {
    int number = 0;    // 0: de la salida al primer paso
    double atS = 0;    // cuando paso por meta, s desde que empezo el seguimiento (negativo: antes de empezarlo)
    double timeS = 0;  // lo que tardo
};
// un piloto por canal fijado al empezar (por orden), su canal (channels), como le ha ido y
// su SNR barrido a barrido (24 B cada uno: ~8 KB en la carrera mas larga medida, 342 barridos)
struct Pilot {
    QString pilotId, name;  // su piloto si venia de una manga guardada (src/heats.h); vacios: se le llama por su numero
    QStringList channels;
    race::ChannelHealth health;
    QVector<Sample> samples;
    // vacio sin cronometrador. pack no las guarda: solo lo usa la version web, que no puede conectar con RotorHazard,
    // y cambiar lo guardado (kMagic) borraria los historiales que ya hay
    QVector<Lap> laps{};
};
struct Race {
    int no = 0;
    QDateTime start, end;  // end invalido: sigue en marcha
    QVector<Pilot> pilots;
    // se ha visto a alguno de sus pilotos; si no, no hay nada que contar (medido: carreras de 0 a 22 s paradas al
    // empezar, sin nadie en el aire)
    bool anySeen() const {
        for (const Pilot &p : pilots)
            if (p.health.seen > 0) return true;
        return false;
    }
};
// un empeoramiento del video de un piloto (race::Evidence): de cuando empeoro a cuando se recupero; su imagen va en
// el evento Shot con el mismo race, pilot y episode
struct Episode {
    int race = 0, pilot = -1, episode = -1;
    QDateTime start, end;  // end invalido: no se recupero antes de acabar la carrera (o de moverlo de canal)
    double startS = 0, endS = 0;  // s desde que empezo el seguimiento
};

// Un corte de un piloto: no se le ha visto entre dos barridos en que si. Desde su ultima SNR medida antes (los pilotos
// se miden cada ~14 s y el analizador los da por presentes kRaceHoldS despues: se perdio entre esa medida y el primer
// barrido sin el) hasta el barrido en que se le vuelve a ver
struct Gap {
    double fromS = 0, toS = 0;  // s desde que empezo el seguimiento
    int channel = 0;            // en cual de Pilot::channels estaba
};
// Los cortes de p, como ChannelHealth::lost: ni antes de salir ni tras aterrizar; tampoco el hueco en que se aplica
// un cambio de canal (movesS: cuando, s desde el seguimiento), mientras el piloto pasa al nuevo
QVector<Gap> dropouts(const Pilot &p, const QVector<double> &movesS);

// Como llego el video de un piloto en una vuelta. Se mide una vez por barrido (~3 s): con menos de kMinLapSamples no
// se puntua
constexpr int kMinLapSamples = 4;
struct LapVideo {
    int measured = 0;      // cuantas medidas; las tres siguientes solo valen si rated()
    int goodPercent = 0;   // de ellas, cuantas con buen video (goodVideo)
    float snrMed = 0, snrLow = 0;
    bool intruder = false;  // alguna vez, otro encima de su canal
    double unseenS = 0;     // lo que duraron en ella sus cortes
    bool rated() const { return measured >= kMinLapSamples; }
};
LapVideo lapVideo(const Pilot &p, const Lap &lap, const QVector<Gap> &gaps);
// La vuelta mas rapida (la salida no cuenta) y la de peor video de las puntuadas, si no fue bueno todo el tiempo:
// indices en Pilot::laps, -1 si no hay con que compararla
struct LapPicks {
    int best = -1, worst = -1;
};
LapPicks pickLaps(const QVector<Lap> &laps, const QVector<LapVideo> &video);

// Los barridos sin ver a su piloto (ChannelHealth::lost) son de los que hay entre la primera y la ultima vez que se le
// vio (antes no habia salido, despues ya habia aterrizado): de cuantos y que porcentaje (0 si no se le ha visto)
inline int lostOf(const race::ChannelHealth &h) { return h.seen + h.lost; }
inline int lostPercent(const race::ChannelHealth &h) {
    return lostOf(h) > 0 ? qRound(100.0 * h.lost / lostOf(h)) : 0;
}

// Todo lo apuntado en el Historial de una ventana, para guardarlo y recuperarlo (la version web, al recargar la pagina)
struct Session {
    QVector<Event> events;
    QVector<Race> races;
    QVector<Episode> episodes;
};
QByteArray pack(const Session &s);
// nada si no es lo que da pack (vacio, de otra version, cortado o danado)
std::optional<Session> unpack(const QByteArray &data);

// su detalle con sus estadisticas detras, como se muestra en el Historial y en los datos exportados
QString detailWithStats(const Event &e);

// Como se llama al piloto index de su carrera: su nombre o "Pilot 2"
QString pilotName(const Pilot &p, int index);

// s desde la salida: "4:05", "1:02:03"
QString raceTime(double s);

// una fila de la vista por piloto: cuantos eventos de cada categoria (Cat) y como le fue
struct Row {
    int race = 0, pilot = -1;  // pilot -1: lo de toda la carrera
    int n[4] = {0, 0, 0, 0};
    const Pilot *rec = nullptr;
    // no se le ha visto nunca (VTX apagado o roto): no ha tenido video, cuenta como un grave
    bool neverSeen() const { return rec && rec->health.sweeps > 0 && rec->health.seen == 0; }
    // aun no hay ningun barrido suyo (parada al empezar): ni bien ni mal, sin datos
    bool noData() const { return rec && rec->health.sweeps == 0; }
    int score() const { return n[0] * 3 + n[1] + (neverSeen() ? 3 : 0); }  // cuantos problemas
};
// Los pilotos de la carrera race (0: de todas) y lo de toda cada carrera: primero los que han tenido problemas (del
// peor video al mejor, y los no vistos), despues los demas; lo de toda la carrera al final. Row::rec apunta a
// races: valido mientras no cambie
QVector<Row> rows(const QVector<Race> &races, const QVector<Event> &events, int race);

}  // namespace racerec
