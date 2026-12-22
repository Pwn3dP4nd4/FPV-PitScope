// RotorHazard (src/rotorhazard.h): lo que sirve su plugin (fpvpitscope-rotorhazard), los canales y pilotos de su manga
// y cuando empieza y para la carrera. Sin red ni RotorHazard.
//   rotorhazard_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>

#include <cstdio>
#include <string>

#include "channel_advisor.h"
#include "fake_rotorhazard.h"
#include "rotorhazard.h"
#include "rotorhazard_link.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// lo que dio el plugin en RotorHazard 4.5.2 con 4 nodos simulados (manga "Final", Ana, nadie, Bea y Carlos)
const QByteArray kRacing = R"({"format": 1, "plugin": "0.1.0", "heat": {"id": 1, "name": "Final"}, "status": "racing",
 "seats": [
  {"seat": 0, "pilot": {"id": 1, "callsign": "Ana", "name": ""}, "frequency": 5658, "band": "R", "channel": 1},
  {"seat": 1, "pilot": null, "frequency": 5732, "band": "R", "channel": 3},
  {"seat": 2, "pilot": {"id": 2, "callsign": "Bea", "name": "Bea P"}, "frequency": 5843, "band": "R", "channel": 6},
  {"seat": 3, "pilot": {"id": 3, "callsign": "Carlos", "name": ""}, "frequency": 5880, "band": "R", "channel": 7}]})";

void parsing() {
    using namespace rotorhazard;
    const Reply r = parse(kRacing);
    check(r.problem == Problem::None && r.state.heatId == 1 && r.state.heatName == QLatin1String("Final") &&
              r.state.status == Status::Racing && r.state.plugin == QLatin1String("0.1.0"),
          "estado: manga, en carrera, version del plugin");
    check(r.state.seats.size() == 4 && r.state.seats[0].pilot == QLatin1String("Ana") && r.state.seats[0].mhz == 5658 &&
              r.state.seats[1].pilot.isEmpty() && r.state.seats[2].pilot == QLatin1String("Bea"),
          "puestos: piloto (su callsign) y frecuencia; vacio, sin piloto");
    const Reply practice = parse(R"({"format": 1, "heat": null, "status": "ready", "seats": []})");
    check(practice.problem == Problem::None && practice.state.heatId == 0 && practice.state.status == Status::Ready,
          "en practica: sin manga");
    for (const auto &[text, st] : {std::pair{"staging", Status::Staging}, {"done", Status::Done}}) {
        const QByteArray json = QByteArray(R"({"format": 1, "heat": null, "seats": [], "status": ")") + text + "\"}";
        check(parse(json).state.status == st, std::string("estado ") + text);
    }
    check(parse(R"({"format": 2, "heat": null, "status": "ready", "seats": []})").problem == Problem::OtherFormat &&
              parse(R"({"format": 2})").format == 2,
          "otra version del formato: se dice, con su numero");
    check(parse("<html>404</html>").problem == Problem::NotState && parse(R"({"error": "x"})").problem ==
                                                                         Problem::NotState,
          "no es el estado del plugin (otra pagina, un error)");
    check(parse(R"({"format": 1, "heat": null, "status": "flying", "seats": []})").problem == Problem::NotState,
          "un estado que no se conoce: no vale");
}

void laps() {
    using namespace rotorhazard;
    const auto seat = [](const char *laps) {
        return parse(rhState(QStringLiteral("Final"), QStringLiteral("racing"), QStringLiteral("Ana=5658"), 40250,
                             {laps}));
    };
    const Reply r = seat(R"([{"number": 0, "at_ms": 2500, "time_ms": 2500},
                             {"number": 1, "at_ms": 32500, "time_ms": 30000}])");
    check(r.state.elapsedS == 40.25, "el reloj de su carrera");
    const QVector<Lap> l = r.state.seats.value(0).laps;
    check(l.size() == 2 && l[0].number == 0 && l[1].number == 1 && l[1].atS == 32.5 && l[1].timeS == 30,
          "vueltas: numero, cuando paso por meta y su tiempo");
    check(seat(R"([{"number": 1, "at_ms": "x", "time_ms": 1}, {"at_ms": 5, "time_ms": 5}, 7,
                   {"number": 2, "at_ms": 9000, "time_ms": -1}])").state.seats.value(0).laps.isEmpty(),
          "vueltas que no se entienden: fuera");
    const Reply old = parse(kRacing);  // el plugin 0.1.0, sin vueltas
    check(old.problem == Problem::None && !old.state.elapsedS && old.state.seats[0].laps.isEmpty(),
          "un plugin sin vueltas: vale, sin ellas");
}

void addresses() {
    using rotorhazard::baseUrl;
    check(baseUrl(QStringLiteral(" 192.168.1.50 ")) == QLatin1String("http://192.168.1.50:5000"),
          "direccion: sin http ni puerto, los de RotorHazard");
    check(baseUrl(QStringLiteral("http://timer.local:8080/")) == QLatin1String("http://timer.local:8080"),
          "direccion con puerto y barra final");
    check(baseUrl(QStringLiteral("[fd00::5]")) == QLatin1String("http://[fd00::5]:5000"),
          "direccion: una IPv6, con sus corchetes");
    check(baseUrl(QStringLiteral("")).isEmpty() && baseUrl(QStringLiteral("http://")).isEmpty() &&
              baseUrl(QStringLiteral("ftp://x")).isEmpty(),
          "vacia o que no vale: vacia");
    check(rotorhazard::stateUrl(QStringLiteral("http://192.168.1.50:5000")) ==
              QLatin1String("http://192.168.1.50:5000/fpvpitscope/state"),
          "la pagina del plugin");
}

void lineups() {
    using namespace rotorhazard;
    const auto channels = advisor::analog_channels("ABEFRL");
    heats::Roster roster;
    const QString bea = heats::addPilot(roster, QStringLiteral("bea"));  // ya estaba, en minusculas
    const Lineup l = lineupOf(roster, parse(kRacing).state, channels);
    check(l.lineup.size() == 3 && l.lineup[0].channel == QLatin1String("R1") &&
              l.lineup[1].channel == QLatin1String("R6") && l.lineup[2].channel == QLatin1String("R7") &&
              !l.lineup[0].hdzero,
          "canales de la manga, en el orden de los puestos; el vacio no");
    check(l.seats == QVector<int>({0, 2, 3}), "de que puesto es cada canal");
    check(l.lineup[1].pilotId == bea && roster.pilots.size() == 3, "el piloto que ya estaba (sin mirar mayusculas)");
    const heats::Pilot *ana = heats::pilot(roster, l.lineup[0].pilotId);
    check(ana && ana->name == QLatin1String("Ana"), "el que no estaba, dado de alta con su nombre");
    const int before = roster.pilots.size();
    lineupOf(roster, parse(kRacing).state, channels);
    check(roster.pilots.size() == before, "otra vez la misma manga: nadie nuevo");

    State odd;
    odd.heatId = 1;
    odd.seats = {{QStringLiteral("Dani"), 5600, QStringLiteral(""), 0},   // fuera de las bandas
                 {QStringLiteral("Eva"), 5865, QStringLiteral("A"), 1},   // A1
                 {QStringLiteral("Fer"), 5864, QStringLiteral(""), 0},    // a 1 MHz de A1, que ya es de Eva
                 {QStringLiteral("Gus"), 0, QStringLiteral(""), 0}};      // nodo apagado
    const Lineup o = lineupOf(roster, odd, channels);
    check(o.lineup.size() == 1 && o.lineup[0].channel == QLatin1String("A1"),
          "por la frecuencia, con su nombre de canal");
    check(o.skipped == QStringList({QStringLiteral("Dani"), QStringLiteral("Fer"), QStringLiteral("Gus")}),
          "los que no se pueden fijar: fuera de canal, repetido o apagado");
    State near;  // R3 5732 y B1 5733: sin banda, el mas cercano
    near.heatId = 1;
    near.seats = {{QStringLiteral("Ana"), 5732, QStringLiteral(""), 0}, {QStringLiteral("Bea"), 5733, QString(), 0}};
    const Lineup n = lineupOf(roster, near, channels);
    check(n.lineup.size() == 2 && n.lineup[0].channel == QLatin1String("R3") &&
              n.lineup[1].channel == QLatin1String("B1"),
          "a 1 MHz de dos canales: el mas cercano");
    State shared;  // F8 y R7 son la misma frecuencia (5880): el nombre que da RotorHazard
    shared.heatId = 1;
    shared.seats = {{QStringLiteral("Ana"), 5880, QStringLiteral("F"), 8}};
    check(lineupOf(roster, shared, channels).lineup.value(0).channel == QLatin1String("F8"),
          "dos canales en la misma frecuencia: el de RotorHazard");

    State practice;  // sin manga: las frecuencias de sus nodos, sin piloto
    practice.seats = {{QString(), 5658, QStringLiteral("R"), 1},
                      {QString(), 0, QString(), 0},       // nodo apagado: no se fija ni se avisa
                      {QString(), 5600, QString(), 0},    // fuera de las bandas
                      {QString(), 5732, QStringLiteral("R"), 3},
                      {QString(), 5658, QStringLiteral("R"), 1}};  // dos nodos en R1
    const int known = roster.pilots.size();
    const Lineup p = lineupOf(roster, practice, channels);
    check(p.lineup.size() == 2 && p.lineup[0].channel == QLatin1String("R1") &&
              p.lineup[1].channel == QLatin1String("R3") && p.lineup[0].pilotId.isEmpty() &&
              p.lineup[1].pilotId.isEmpty() && roster.pilots.size() == known,
          "en practica: las frecuencias de los nodos, sin piloto");
    check(p.skipped == QStringList({QStringLiteral("5600 MHz")}),
          "en practica: fuera de canal, por su frecuencia: " + p.skipped.join(QStringLiteral(", ")).toStdString());
}

void races() {
    using namespace rotorhazard;
    check(raceCommand(Status::Staging, Status::Racing) == RaceCmd::Start, "empieza la carrera: empezar");
    check(raceCommand(Status::Racing, Status::Done) == RaceCmd::Stop && raceCommand(Status::Racing, Status::Ready) ==
                                                                            RaceCmd::Stop,
          "acaba o se descarta: parar");
    check(raceCommand(Status::Racing, Status::Racing) == RaceCmd::None &&
              raceCommand(Status::Ready, Status::Staging) == RaceCmd::None &&
              raceCommand(Status::Staging, Status::Ready) == RaceCmd::None &&
              raceCommand(Status::Done, Status::Ready) == RaceCmd::None,
          "lo demas (cuenta atras, cancelada, guardar): nada");
}
// La conexion, contra un RotorHazard falso (test/fake_rotorhazard.h)
void link() {
    using namespace rotorhazard;
    FakeRotorHazard rh;
    rh.body = rhState(QStringLiteral("Final"), QStringLiteral("racing"), QStringLiteral("Ana=5658"));
    Link l;
    QSignalSpy got(&l, &Link::replied), lost(&l, &Link::unreachable);
    l.setBase(baseUrl(rh.address()));
    check(got.wait(3000) && got.last().at(0).value<Reply>().state.heatName == QLatin1String("Final") &&
              rh.lastPath == "/fpvpitscope/state",
          "conexion: pide la pagina del plugin y lee la manga");
    QElapsedTimer t;
    t.start();
    while (got.size() < 3 && t.elapsed() < 3000) got.wait(100);
    check(got.size() >= 3 && t.elapsed() >= 2 * kPollMs - 100, "pregunta otra vez cada medio segundo");
    rh.status = "404 NOT FOUND";
    rh.body = "<html>Not Found</html>";
    t.restart();
    const auto noPlugin = [&] { return got.last().at(0).value<Reply>().problem == Problem::NotState; };
    while (!noPlugin() && t.elapsed() < 3000) got.wait(100);
    check(noPlugin() && lost.isEmpty(), "sin el plugin (404): contesta, pero no es su pagina");
    rh.close();
    check(lost.wait(kTimeoutMs + 2000), "RotorHazard apagado: no contesta");
    l.setBase(QString());
    const int asked = rh.requests;
    QTest::qWait(3 * kPollMs);
    check(rh.requests == asked, "sin direccion: deja de preguntar");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    parsing();
    laps();
    addresses();
    lineups();
    races();
    link();
    std::printf(failures ? "HAY %d FALLO(S)\n" : "TODO OK\n", failures);
    return failures ? 1 : 0;
}
