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

class QAbstractButton;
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
    // En un movil, mas bajo: las bandas como pestanas ("manualBand:R"...) y debajo solo los canales de la elegida,
    // cada uno con su numero (sus MHz, debajo al elegirlo). Con la rejilla entera, de la lista de pilotos de encima se
    // veia uno
    void setCompact(bool on);

signals:
    void chosen(const QString &name, double mhz, bool hdzero);

protected:
    void paintEvent(QPaintEvent *e) override;  // una tarjeta, como las de los pilotos (src/pilot_delegate.cpp)

private:
    void setHdzero(bool on);  // el tipo: marca su boton y apaga los canales que HDZero no usa
    void mark(const QString &name);
    void showText(const QString &channels, double mhz);  // debajo: "F4  5800 MHz  HDZero", o que hacer
    void typeClicked(bool hdzero);
    void showBand(QChar band);  // en un movil, la pestana de esa banda y sus canales

    QLabel *title_, *text_;  // "Canal manual" y el canal marcado con sus MHz ("F4  5800 MHz")
    QPushButton *analog_, *hdzero_;
    QHash<QString, QAbstractButton *> channels_;  // por nombre ("R1")
    QHash<QChar, QPushButton *> bands_;           // las pestanas de un movil
    QList<QLabel *> bandLabels_;                  // la letra de cada fila, en un ordenador
    QWidget *bandTabs_;
    QChar band_ = QLatin1Char('R');               // la pestana elegida
    bool compact_ = false;
    QString marked_;                          // el canal marcado ("" ninguno)
    double watchingMHz_ = -1;
    bool watchingHdz_ = false;
};
