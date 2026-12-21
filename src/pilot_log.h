#pragma once
// Historial por piloto, entre sesiones: de cada carrera, una linea por piloto con nombre (src/heats.h) que se ha
// seguido, con como le fue. Sin widgets. Se guarda como JSON en una clave del .ini (localStorage en la web), con un
// tope de lineas (las mas viejas se van); se comprueba al leerlo (parse)
#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

#include "race_record.h"

class QSettings;

namespace pilotlog {

struct Entry {
    QString pilotId;
    QDateTime when;        // cuando empezo la carrera
    QString heat;          // la manga, como se llamaba entonces (vacio: sin manga)
    QStringList channels;  // por los que paso (un cambio aplicado en carrera: dos)
    int sweeps = 0, seen = 0;  // barridos seguido y en cuantos se le vio
    float snrMed = 0, snrLow = 0, quality = 0;  // dB (race::ChannelHealth); sin sentido si no se le vio
    int lostPct = 0, intruderPct = 0;           // cortes y senales ajenas encima de su canal, % de sus barridos
    int serious = 0, warnings = 0;              // eventos del Historial (racerec::Cat)
    bool neverSeen() const { return sweeps > 0 && seen == 0; }
};

// Las lineas de una carrera acabada: sus pilotos con id y algun barrido; nada si no se vio a nadie (parada al empezar)
QVector<Entry> entriesOf(const racerec::Race &race, const QVector<racerec::Event> &events, const QString &heat);

// lo de un piloto, de todas sus carreras
struct ChannelStat {
    QString channel;
    int races = 0, seen = 0;  // carreras que acabo en el, y en cuantas se le vio
    float quality = 0;        // mediana de las carreras en que se le vio en el
};
struct Summary {
    int races = 0, unseen = 0;  // carreras y en cuantas no se le vio nunca
    float quality = 0, snrMed = 0;  // medianas de las carreras en que se le vio
    int lostPct = 0;                // media
    int serious = 0, warnings = 0;  // en total
    QVector<ChannelStat> channels;  // el canal en que acabo cada carrera; del de mejor calidad al de peor
};
Summary summarize(const QVector<Entry> &mine);

constexpr int kMaxEntries = 2000;  // ~150 B cada una en JSON: ~300 KB en el .ini o el localStorage (5 MB)
struct Log {
    QVector<Entry> entries;  // de la mas vieja a la mas nueva
    void add(const QVector<Entry> &more);  // y quita las mas viejas por encima de kMaxEntries
    QVector<Entry> of(const QString &pilotId) const;  // las suyas, de la mas nueva a la mas vieja
};

QByteArray toJson(const Log &l);
Log parse(const QByteArray &json);  // descarta las lineas sin piloto o sin fecha; danado: vacio

constexpr const char *kSettingsKey = "pilots/log";
Log load(QSettings &s);
void save(QSettings &s, const Log &l);

}  // namespace pilotlog
