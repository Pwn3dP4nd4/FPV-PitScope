#pragma once
#include <QDialog>
#include <QStringList>
#include <QVector>

class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;

// Elegir que canales estandar escanea "Escanear" (bandas A, B, E, F, R, L de kp::fpv_channels()) y si se busca
// tambien HDZero en los suyos. Nombres de canal ("R4"); lista vacia = todos (plan completo de kepyur, tambien
// frecuencias no estandar).
class ScanChannelsDialog : public QDialog {
    Q_OBJECT
public:
    explicit ScanChannelsDialog(const QStringList &selected, bool hdzero, QWidget *parent = nullptr);
    QStringList selected() const;  // vacia = todos
    bool hdzero() const;           // buscar tambien HDZero en sus canales

    static QVector<double> frequencies(const QStringList &names);        // MHz de cada canal analogico conocido
    // donde buscar HDZero: los elegidos que son canales suyos (chnames::hdzeroChannel); todos o sin buscarlo, ninguno
    static QVector<double> hdzeroFrequencies(const QStringList &names, bool hdzero);
    static QString bandTitle(QChar band);  // "R  Raceband" (tambien el canal manual de Video, src/channel_picker.h)

private:
    struct Band {
        QCheckBox *box;
        QVector<QCheckBox *> channels;
    };
    void addBand(QGridLayout *grid, const QStringList &names, const QStringList &selected, int perRow);
    void markHdzero();
    void setAll(bool on);
    void refresh();
    QVector<Band> bands_;
    QCheckBox *hdzero_;
    QLabel *hint_;
    QLabel *summary_;
    QPushButton *ok_;
};
