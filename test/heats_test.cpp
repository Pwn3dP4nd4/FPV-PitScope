// Pilotos con nombre y mangas guardadas (src/heats.h): altas, cambios, canales de cada manga y guardado. Sin adaptador.
//   heats_test              sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QSettings>

#include <cstdio>
#include <string>

#include "heats.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

void pilots() {
    heats::Roster r;
    const QString ana = heats::addPilot(r, QStringLiteral("  Ana "));
    check(!ana.isEmpty() && heats::pilot(r, ana) && heats::pilot(r, ana)->name == QLatin1String("Ana"),
          "alta de un piloto: nombre sin espacios a los lados");
    check(heats::addPilot(r, QStringLiteral("   ")).isEmpty() && r.pilots.size() == 1, "sin nombre: no se da de alta");
    const QString ana2 = heats::addPilot(r, QStringLiteral("Ana"));
    check(!ana2.isEmpty() && ana2 != ana, "dos pilotos con el mismo nombre: ids distintos");
    check(heats::renamePilot(r, ana, QStringLiteral("Ana P")) && heats::pilot(r, ana)->name == QLatin1String("Ana P"),
          "cambiar el nombre: el id sigue");
    check(!heats::renamePilot(r, ana, QStringLiteral(" ")) && heats::pilot(r, ana)->name == QLatin1String("Ana P"),
          "cambiar a un nombre vacio: no");
    check(!heats::renamePilot(r, QStringLiteral("nadie"), QStringLiteral("X")), "cambiar uno que no existe: no");
}

void heatsAndChannels() {
    heats::Roster r;
    const QString ana = heats::addPilot(r, QStringLiteral("Ana"));
    const QString bea = heats::addPilot(r, QStringLiteral("Bea"));
    const QString car = heats::addPilot(r, QStringLiteral("Carlos"));
    const QString h1 = heats::addHeat(r, QStringLiteral("Manga 1"));
    check(!h1.isEmpty() && heats::heat(r, h1)->name == QLatin1String("Manga 1"), "alta de una manga");
    check(heats::addHeat(r, QString()).isEmpty(), "manga sin nombre: no");

    check(heats::assign(r, h1, ana, QStringLiteral("R1"), false), "Ana en R1");
    check(heats::assign(r, h1, bea, QStringLiteral("R3"), true), "Bea en R3 HDZero");
    check(!heats::assign(r, h1, car, QStringLiteral("R1"), false), "Carlos en R1, que es de Ana: no");
    check(!heats::assign(r, h1, car, QStringLiteral("R3"), false), "Carlos analogico en R3, HDZero de Bea: no");
    check(!heats::assign(r, h1, car, QString(), false), "sin canal: no");
    check(!heats::assign(r, h1, QStringLiteral("nadie"), QStringLiteral("R5"), false), "un piloto que no existe: no");
    check(!heats::assign(r, QStringLiteral("ninguna"), car, QStringLiteral("R5"), false), "una manga que no existe: no");
    check(heats::assign(r, h1, car, QStringLiteral("R5"), false), "Carlos en R5");
    check(heats::pinsOf(*heats::heat(r, h1)) == QStringList({"R1", "hdz:R3", "R5"}),
          "canales de la manga, en su orden, como \"analyzer/pinned\"");

    check(heats::assign(r, h1, ana, QStringLiteral("R7"), false) &&
              heats::pinsOf(*heats::heat(r, h1)) == QStringList({"R7", "hdz:R3", "R5"}),
          "otro canal para Ana: cambia el suyo, en su sitio");
    check(heats::assign(r, h1, ana, QStringLiteral("R7"), false), "el mismo canal que ya tenia: si");

    heats::unassign(r, h1, bea);
    check(heats::pinsOf(*heats::heat(r, h1)) == QStringList({"R7", "R5"}), "quitar a Bea de la manga");

    const QString h2 = heats::addHeat(r, QStringLiteral("Manga 2"));
    heats::assign(r, h2, car, QStringLiteral("R1"), false);
    heats::removePilot(r, car);
    check(!heats::pilot(r, car) && heats::pinsOf(*heats::heat(r, h1)) == QStringList({"R7"}) &&
              heats::heat(r, h2)->lineup.isEmpty(),
          "borrar a Carlos: sale de todas las mangas");

    heats::removeHeat(r, h2);
    check(!heats::heat(r, h2) && r.heats.size() == 1 && r.pilots.size() == 2, "borrar una manga: los pilotos siguen");
    check(heats::renameHeat(r, h1, QStringLiteral("Final")) && heats::heat(r, h1)->name == QLatin1String("Final"),
          "cambiar el nombre de una manga");
}

void slots_() {
    // cambiar una fila de la manga en su sitio (la ventana de mangas): por que no, si no se puede
    heats::Roster r;
    const QString ana = heats::addPilot(r, QStringLiteral("Ana")), bea = heats::addPilot(r, QStringLiteral("Bea")),
                  car = heats::addPilot(r, QStringLiteral("Carlos"));
    const QString h = heats::addHeat(r, QStringLiteral("M"));
    heats::assign(r, h, ana, QStringLiteral("R1"), false);
    heats::assign(r, h, bea, QStringLiteral("R2"), false);
    using heats::Refusal;
    check(heats::setSlot(r, h, 1, {car, QStringLiteral("R2"), false}) == Refusal::None &&
              heats::heat(r, h)->lineup[1].pilotId == car,
          "fila 2: Carlos en lugar de Bea, en el mismo canal");
    check(heats::setSlot(r, h, 1, {ana, QStringLiteral("R2"), false}) == Refusal::PilotTaken,
          "fila 2: Ana, que ya esta en la fila 1: no");
    check(heats::setSlot(r, h, 1, {car, QStringLiteral("R1"), true}) == Refusal::ChannelTaken,
          "fila 2: R1 HDZero, el canal de Ana: no");
    check(heats::setSlot(r, h, 1, {car, QString(), false}) == Refusal::NoChannel, "fila 2: sin canal: no");
    check(heats::setSlot(r, h, 1, {QStringLiteral("nadie"), QStringLiteral("R5"), false}) == Refusal::NoSuchPilot,
          "fila 2: un piloto que no existe: no");
    check(heats::setSlot(r, h, 2, {car, QStringLiteral("R5"), false}) == Refusal::NoSuchSlot &&
              heats::setSlot(r, QStringLiteral("x"), 0, {car, QStringLiteral("R5"), false}) == Refusal::NoSuchSlot,
          "una fila o una manga que no existen: no");
    check(heats::pinsOf(*heats::heat(r, h)) == QStringList({"R1", "R2"}), "lo rechazado no cambia nada");
}

void json() {
    heats::Roster r;
    const QString ana = heats::addPilot(r, QStringLiteral("Ana"));
    const QString bea = heats::addPilot(r, QStringLiteral("Bea \"la rapida\""));
    const QString h1 = heats::addHeat(r, QStringLiteral("Manga 1"));
    heats::assign(r, h1, bea, QStringLiteral("F4"), true);
    heats::assign(r, h1, ana, QStringLiteral("R2"), false);

    const heats::Roster back = heats::parse(heats::toJson(r));
    check(back.pilots.size() == 2 && heats::pilot(back, bea) &&
              heats::pilot(back, bea)->name == QLatin1String("Bea \"la rapida\""),
          "JSON: los pilotos vuelven con su id y su nombre");
    check(back.heats.size() == 1 && heats::heat(back, h1) &&
              heats::pinsOf(*heats::heat(back, h1)) == QStringList({"hdz:F4", "R2"}) &&
              heats::heat(back, h1)->lineup[0].pilotId == bea,
          "JSON: la manga vuelve con sus pilotos y canales, en su orden");

    check(heats::parse("{no es json").pilots.isEmpty(), "JSON danado: vacio");
    check(heats::parse(QByteArray()).heats.isEmpty(), "nada guardado: vacio");

    const QByteArray dirty = R"({"pilots":[{"id":"a","name":"Ana"},{"id":"","name":"Sin id"},{"id":"b","name":"  "},
        {"id":"a","name":"Repetido"},{"id":"c","name":"Carlos"}],
      "heats":[{"id":"h","name":"M","lineup":[{"pilot":"a","channel":"R1"},{"pilot":"x","channel":"R2"},
        {"pilot":"c","channel":"R1"},{"pilot":"a","channel":"R4"},{"pilot":"c","channel":""},
        {"pilot":"c","channel":"R5","hdzero":true}]},{"id":"","name":"Sin id","lineup":[]},
        {"id":"h","name":"Repetida"}]})";
    const heats::Roster clean = heats::parse(dirty);
    check(clean.pilots.size() == 2 && clean.pilots[0].name == QLatin1String("Ana") &&
              clean.pilots[1].name == QLatin1String("Carlos"),
          "JSON con basura: solo los pilotos con id unico y nombre");
    check(clean.heats.size() == 1 && heats::pinsOf(clean.heats[0]) == QStringList({"R1", "hdz:R5"}),
          "JSON con basura: huecos de pilotos que existen, sin repetir piloto ni canal");
}

void settings() {
    const QString ini = QDir::tempPath() + QStringLiteral("/heats_test");
    QDir(ini).removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini);
    QSettings s(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("heats_test"), QStringLiteral("heats_test"));

    check(heats::load(s).pilots.isEmpty(), "sin nada guardado: vacio");
    heats::Roster r;
    const QString ana = heats::addPilot(r, QStringLiteral("Ana"));
    const QString h1 = heats::addHeat(r, QStringLiteral("Manga 1"));
    heats::assign(r, h1, ana, QStringLiteral("R8"), false);
    heats::save(s, r);
    s.sync();

    QSettings again(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("heats_test"),
                    QStringLiteral("heats_test"));
    const heats::Roster back = heats::load(again);
    check(back.pilots.size() == 1 && back.heats.size() == 1 && heats::pinsOf(back.heats[0]) == QStringList({"R8"}),
          "guardado en el .ini y leido de nuevo");

    // danado (a medio escribir): se lee vacio, pero lo que habia no se pierde al guardar otra vez
    const QString broken = QStringLiteral("{\"pilots\":[{\"id\":\"1\",\"name\":\"Ana\"");
    again.setValue(QLatin1String(heats::kSettingsKey), broken);
    check(heats::load(again).pilots.isEmpty(), "danado: se lee vacio");
    heats::save(again, r);
    check(again.value(QLatin1String(heats::kSettingsKey) + QLatin1String("Damaged")).toString() == broken,
          "danado: al guardar otra vez queda una copia de lo que habia");
    check(heats::load(again).pilots.size() == 1, "danado: lo guardado despues se lee");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    pilots();
    heatsAndChannels();
    slots_();
    json();
    settings();
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "TODO OK");
    return failures ? 1 : 0;
}
