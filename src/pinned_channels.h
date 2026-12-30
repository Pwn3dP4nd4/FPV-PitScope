#pragma once
// Los canales fijados en la lista de pilotos de Video (clic derecho en un canal del canal manual, o arrastrarlo a la
// lista): salen arriba, antes de los del escaneo, para verlos con un clic. Se guardan en el .ini ("R1" analogico,
// "hdz:R1" HDZero, como las mangas en src/heats_dialog.cpp) y se comprueban al leerlos.
#include <QString>
#include <QVector>

#include <optional>

namespace pinned {

struct Channel {
    QString name;         // "R1": uno de kp::fpv_channels()
    bool hdzero = false;  // solo en un canal de HDZero (chnames::hdzeroChannel)
    QString key() const;  // como se guarda: "R1", "hdz:R1"
    double mhz() const;
    bool operator==(const Channel &o) const { return name == o.name && hdzero == o.hdzero; }
};

// lo guardado: el canal, si existe y admite ese tipo
std::optional<Channel> parse(const QString &key);
bool contains(const QVector<Channel> &list, const Channel &c);
// fijado si no estaba, quitado si estaba (el mismo canal con el otro tipo es otro)
QVector<Channel> toggled(QVector<Channel> list, const Channel &c);
// el .ini: al leer se saltan los que no valen y los repetidos
QVector<Channel> load();
void save(const QVector<Channel> &list);

}  // namespace pinned
