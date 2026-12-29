// Los canales fijados en la lista de pilotos (src/pinned_channels.h): como se guardan y se leen del .ini. Sin
// adaptador.
//   pinned_channels_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QSettings>

#include <cstdio>

#include "app_settings.h"
#include "pinned_channels.h"

namespace {
int failures = 0;

void check(bool ok, const char *what) {
    std::printf("%-66s %s\n", what, ok ? "ok" : "FALLO");
    if (!ok) failures++;
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QString ini = QDir::tempPath() + QStringLiteral("/pinned_channels_test");
    QDir(ini).removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini);

    // como en las mangas (src/heats_dialog.cpp): "R1" analogico, "hdz:R1" HDZero
    const auto r1 = pinned::parse(QStringLiteral("R1")), hdz = pinned::parse(QStringLiteral("hdz:R1"));
    check(r1 && r1->name == QLatin1String("R1") && !r1->hdzero && r1->mhz() == 5658, "\"R1\": R1 analogico, 5658");
    check(hdz && hdz->name == QLatin1String("R1") && hdz->hdzero, "\"hdz:R1\": R1 HDZero");
    check(r1->key() == QLatin1String("R1") && hdz->key() == QLatin1String("hdz:R1"), "y se guardan igual");
    // lo que viene del .ini se comprueba al leerlo: ni canales que no existen ni HDZero donde no lo hay
    check(!pinned::parse(QStringLiteral("Z9")) && !pinned::parse(QString()) && !pinned::parse(QStringLiteral("hdz:")),
          "un canal que no existe: no");
    check(!pinned::parse(QStringLiteral("hdz:A1")) && pinned::parse(QStringLiteral("A1")),
          "A1: analogico si, HDZero no (no es uno de sus canales)");

    // fijar y quitar: el mismo canal con otro tipo es otro
    QVector<pinned::Channel> list;
    list = pinned::toggled(list, *hdz);
    list = pinned::toggled(list, *r1);
    check(list.size() == 2 && list[0] == *hdz && list[1] == *r1, "fijados en el orden en que se fijan");
    list = pinned::toggled(list, *hdz);
    check(list.size() == 1 && list[0] == *r1, "otra vez: se quita");
    check(pinned::contains(list, *r1) && !pinned::contains(list, *hdz), "contains");

    // en el .ini, y al leerlo se saltan los que no valen (editado a mano, de otra version)
    pinned::save({*hdz, *r1});
    check(pinned::load() == (QVector<pinned::Channel>{*hdz, *r1}), "se guardan y se leen");
    appSettings().setValue("video/pinnedChannels", QStringList{QStringLiteral("F4"), QStringLiteral("hdz:B2"),
                                                               QStringLiteral("nada"), QStringLiteral("F4")});
    check(pinned::load() == QVector<pinned::Channel>{*pinned::parse(QStringLiteral("F4"))},
          "del .ini: los que no valen y los repetidos, fuera");

    std::printf("%s (%d fallo(s))\n", failures ? "FALLO" : "OK", failures);
    return failures ? 1 : 0;
}
