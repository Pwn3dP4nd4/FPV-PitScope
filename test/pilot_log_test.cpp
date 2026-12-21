// Historial por piloto (src/pilot_log.h): lo que se apunta de cada carrera, el resumen de un piloto y el guardado.
// Sin adaptador.
//   pilot_log_test          sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QSettings>

#include <cmath>
#include <cstdio>
#include <string>

#include "pilot_log.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

const QDateTime kStart(QDate(2026, 12, 21), QTime(18, 30));

racerec::Pilot pilot(const char *id, const QStringList &channels, float quality, int seen = 40) {
    racerec::Pilot p;
    p.pilotId = QString::fromLatin1(id);
    p.name = QString::fromLatin1(id).toUpper();
    p.channels = channels;
    p.health.sweeps = 50;
    p.health.seen = seen;
    p.health.lost = seen > 0 ? 4 : 0;
    p.health.intruders = 10;
    p.health.snr_med = quality + 6;
    p.health.snr_low = quality + 2;
    p.health.quality = quality;
    return p;
}

racerec::Event event(racerec::Ev kind, int race, int pilot) {
    racerec::Event e;
    e.kind = kind;
    e.race = race;
    e.pilot = pilot;
    return e;
}

pilotlog::Entry entry(const char *id, int day, const char *channel, float quality, bool seen = true) {
    pilotlog::Entry e;
    e.pilotId = QString::fromLatin1(id);
    e.when = kStart.addDays(day);
    e.channels = {QString::fromLatin1(channel)};
    e.sweeps = 50;
    e.seen = seen ? 40 : 0;
    e.quality = quality;
    e.snrMed = quality + 6;
    e.lostPct = seen ? 10 : 0;
    return e;
}

void fromRace() {
    racerec::Race r;
    r.no = 3;
    r.start = kStart;
    r.pilots = {pilot("ana", {"R1"}, 21), pilot("", {"R3"}, 15), pilot("bea", {"R6", "F3"}, 4),
                pilot("eva", {"R8"}, 0, 0)};
    r.pilots[2].health.lost = 7;  // 7 de 47 (40 vistos + 7 perdidos)
    const QVector<racerec::Event> ev{event(racerec::Ev::Problem, 3, 2), event(racerec::Ev::Problem, 3, 2),
                                     event(racerec::Ev::Warn, 3, 2),    event(racerec::Ev::Warn, 3, 0),
                                     event(racerec::Ev::Problem, 2, 0)};  // de otra carrera: no cuenta
    const QVector<pilotlog::Entry> e = pilotlog::entriesOf(r, ev, QStringLiteral("Heat 1"));
    check(e.size() == 3 && e[0].pilotId == QLatin1String("ana") && e[1].pilotId == QLatin1String("bea") &&
              e[2].pilotId == QLatin1String("eva"),
          "carrera: una linea por piloto con id (el de sin manga, no)");
    if (e.size() != 3) return;
    check(e[1].when == kStart && e[1].heat == QLatin1String("Heat 1") && e[1].channels == QStringList({"R6", "F3"}),
          "Bea: cuando, en que manga y por que canales");
    check(e[1].quality == 4 && e[1].snrMed == 10 && e[1].snrLow == 6 && e[1].lostPct == 15 && e[1].intruderPct == 20,
          "Bea: calidad, SNR, cortes (7 de 47) e intrusos (10 de 50)");
    check(e[1].serious == 2 && e[1].warnings == 1 && e[0].serious == 0 && e[0].warnings == 1,
          "graves y avisos de cada uno, solo de esta carrera");
    check(e[2].neverSeen() && !e[0].neverSeen(), "Eva: no se la vio nunca");

    racerec::Race empty = r;
    for (auto &p : empty.pilots) p.health.seen = 0;
    check(pilotlog::entriesOf(empty, {}, QString()).isEmpty(), "sin nadie en el aire (parada al empezar): nada");
    racerec::Race noSweeps = r;
    noSweeps.pilots[0].health.sweeps = 0;
    check(pilotlog::entriesOf(noSweeps, {}, QString()).size() == 2, "un piloto sin barridos: sin linea");
}

void summary() {
    const QVector<pilotlog::Entry> mine{entry("ana", 0, "R1", 20), entry("ana", 1, "R1", 16), entry("ana", 2, "R3", 8),
                                        entry("ana", 3, "R1", 0, false), entry("ana", 4, "R5", 25)};
    const pilotlog::Summary s = pilotlog::summarize(mine);
    check(s.races == 5 && s.unseen == 1, "resumen: 5 carreras, en una no se la vio");
    check(s.quality == 18 && s.snrMed == 24, "resumen: medianas de calidad y SNR de las carreras en que se la vio");
    check(s.lostPct == 10, "resumen: cortes, la media de las carreras en que se la vio");
    check(s.channels.size() == 3 && s.channels[0].channel == QLatin1String("R5") &&
              s.channels[1].channel == QLatin1String("R1") && s.channels[1].races == 3 && s.channels[1].seen == 2 && s.channels[1].quality == 18 &&
              s.channels[2].channel == QLatin1String("R3"),
          "resumen: por canal, del de mejor calidad al de peor (R1: 3 carreras, una sin verla)");
    check(pilotlog::summarize({}).races == 0, "resumen sin carreras: vacio");
}

void log() {
    pilotlog::Log l;
    l.add({entry("ana", 0, "R1", 20), entry("bea", 0, "R3", 10)});
    l.add({entry("ana", 1, "R2", 18)});
    const QVector<pilotlog::Entry> ana = l.of(QStringLiteral("ana"));
    check(ana.size() == 2 && ana[0].when > ana[1].when, "las de un piloto, de la mas nueva a la mas vieja");

    pilotlog::Log full;
    for (int i = 0; i < pilotlog::kMaxEntries + 5; i++) full.add({entry("ana", i, "R1", float(i % 30))});
    check(full.entries.size() == pilotlog::kMaxEntries && full.entries.front().when == kStart.addDays(5),
          "con el tope lleno, se van las mas viejas");

    const pilotlog::Log back = pilotlog::parse(pilotlog::toJson(l));
    check(back.entries.size() == 3 && back.entries[0].pilotId == QLatin1String("ana") &&
              back.entries[0].when == kStart && back.entries[0].channels == QStringList({"R1"}) &&
              back.entries[0].quality == 20 && back.entries[0].seen == 40 && back.entries[1].snrMed == 16,
          "JSON: vuelve todo igual");
    check(pilotlog::parse("{roto").entries.isEmpty(), "JSON danado: vacio");
    check(pilotlog::parse(R"({"entries":[{"pilot":"","when":"2026-12-21T18:30:00"},{"pilot":"ana"},
        {"pilot":"ana","when":"2026-12-21T18:30:00","channels":["R1"]}]})").entries.size() == 1,
          "JSON: sin piloto o sin fecha, fuera");

    const QString ini = QDir::tempPath() + QStringLiteral("/pilot_log_test");
    QDir(ini).removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini);
    {
        QSettings s(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("t"), QStringLiteral("t"));
        check(pilotlog::load(s).entries.isEmpty(), "sin nada guardado: vacio");
        pilotlog::save(s, l);
    }
    QSettings s(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("t"), QStringLiteral("t"));
    check(pilotlog::load(s).entries.size() == 3, "guardado en el .ini y leido de nuevo");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    fromRace();
    summary();
    log();
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "TODO OK");
    return failures ? 1 : 0;
}
