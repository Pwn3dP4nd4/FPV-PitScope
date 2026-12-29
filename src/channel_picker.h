#pragma once
// El canal manual de Video: las bandas y sus canales a la vista (una fila por banda, en el orden de
// chnames::kBandOrder) y si es video analogico o HDZero. Antes era un desplegable con los 48 canales seguidos: habia
// que buscar el tuyo entre todos, y HDZero solo se podia ver desde un piloto del escaneo.
// Un clic en un canal lo pide (chosen); con HDZero solo se pueden elegir sus canales (chnames::hdzeroChannel).
// Cambiar de tipo viendo un canal de la lista lo pide otra vez, en el mismo canal, con el tipo nuevo.
// Para las pruebas (objectName): "manual:R1"... cada canal, "manualAnalog" y "manualHdzero" el tipo.
#include <QHash>
#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;

class ChannelPicker : public QWidget {
    Q_OBJECT
public:
    explicit ChannelPicker(QWidget *parent = nullptr);
    void retranslate();
    // lo que ve la radio (0: nada): se marca su canal, si es uno de la lista sin dudas, y su tipo. Solo cuando cambia:
    // la radio lo repite varias veces por segundo y no debe deshacer lo que el usuario acaba de tocar
    void setWatching(double mhz, bool hdzero);

signals:
    void chosen(const QString &name, double mhz, bool hdzero);

private:
    void setHdzero(bool on);  // el tipo: marca su boton y apaga los canales que HDZero no usa
    void mark(const QString &name);
    void typeClicked(bool hdzero);

    QLabel *title_, *text_;  // "Canal manual" y el canal marcado con sus MHz ("F4  5800 MHz")
    QPushButton *analog_, *hdzero_;
    QHash<QString, QPushButton *> channels_;  // por nombre ("R1")
    QString marked_;                          // el canal marcado ("" ninguno)
    double watchingMHz_ = -1;
    bool watchingHdz_ = false;
};
