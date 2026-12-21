#pragma once
// Pilotos con nombre y mangas guardadas (cada una, sus pilotos y el canal de cada uno), sin widgets. Al elegir una
// manga antes de la carrera se fijan sus canales (pinsOf) y cada canal lleva el nombre de su piloto.
// Se guardan como JSON en una sola clave del .ini (localStorage en la web): son pocos datos y se comprueban al
// leerlos (parse); dentro solo circula un Roster valido.
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

class QSettings;

namespace heats {

struct Pilot {
    QString id;    // fijo: el historial por piloto no depende del nombre (se puede cambiar)
    QString name;  // sin espacios a los lados, nunca vacio
};
// un piloto en una manga y su canal
struct Slot {
    QString pilotId;
    QString channel;  // "R3"
    bool hdzero = false;
};
struct Heat {
    QString id;
    QString name;
    QVector<Slot> lineup;  // en el orden en que se fijan; cada piloto y cada canal, una vez como mucho
};
struct Roster {
    QVector<Pilot> pilots;
    QVector<Heat> heats;
};

const Pilot *pilot(const Roster &r, const QString &id);
const Heat *heat(const Roster &r, const QString &id);

// Devuelven el id nuevo, o vacio si el nombre lo esta (sin contar los espacios)
QString addPilot(Roster &r, const QString &name);
QString addHeat(Roster &r, const QString &name);
// false si no existe o el nombre nuevo esta vacio
bool renamePilot(Roster &r, const QString &id, const QString &name);
bool renameHeat(Roster &r, const QString &id, const QString &name);
// el piloto sale tambien de las mangas en que estaba
void removePilot(Roster &r, const QString &id);
void removeHeat(Roster &r, const QString &id);

// Pone al piloto en la manga con este canal (si ya estaba, le cambia el canal). false si la manga o el piloto no
// existen, el canal esta vacio o ya es de otro piloto de la manga (dos VTX en la misma frecuencia se pisan, tambien
// un analogico y un HDZero)
bool assign(Roster &r, const QString &heatId, const QString &pilotId, const QString &channel, bool hdzero);
void unassign(Roster &r, const QString &heatId, const QString &pilotId);
// Cambia la fila index de la manga (piloto y canal) en su sitio. Si no se puede, por que, y no cambia nada
enum class Refusal { None, NoSuchSlot, NoSuchPilot, NoChannel, PilotTaken, ChannelTaken };
Refusal setSlot(Roster &r, const QString &heatId, int index, const Slot &s);

// El canal de un hueco, o de toda la manga en su orden, como los guarda el analizador en "analyzer/pinned" ("R3",
// "hdz:R3")
QString pinOf(const Slot &s);
QStringList pinsOf(const Heat &h);

// JSON <-> Roster. parse descarta lo que no vale (sin id o sin nombre, ids repetidos, huecos de pilotos que no
// existen, pilotos o canales repetidos en una manga); un JSON danado da un Roster vacio
QByteArray toJson(const Roster &r);
Roster parse(const QByteArray &json);

constexpr const char *kSettingsKey = "heats/roster";
Roster load(QSettings &s);
void save(QSettings &s, const Roster &r);

}  // namespace heats
