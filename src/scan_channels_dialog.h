#pragma once
#include <QDialog>
#include <QStringList>
#include <QVector>

class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;

// Elegir que canales estandar escanea "Escanear" (bandas A, B, E, F, R, L de kp::fpv_channels()) y en cuales se
// busca HDZero (su fila). Nombres de canal ("R4") y, los de HDZero, como en las mangas ("hdz:R1"); lista vacia =
// todos (plan completo de kepyur, tambien frecuencias no estandar).
class ScanChannelsDialog : public QDialog {
    Q_OBJECT
public:
    explicit ScanChannelsDialog(const QStringList &selected, QWidget *parent = nullptr);
    QStringList selected() const;  // vacia = todos

    static QVector<double> frequencies(const QStringList &names);        // MHz de cada canal analogico conocido
    static QVector<double> hdzeroFrequencies(const QStringList &names);  // los de HDZero ("hdz:R1")
    static QString bandTitle(QChar band);  // "R  Raceband" (tambien el canal manual de Video, src/channel_picker.h)

private:
    struct Band {
        QCheckBox *box;
        QVector<QCheckBox *> channels;
    };
    QCheckBox *addBand(QGridLayout *grid, const QString &title, const QVector<QStringList> &rows,
                       const QStringList &selected, int perRow);
    void setAll(bool on);
    void refresh();
    QVector<Band> bands_;
    QLabel *summary_;
    QPushButton *ok_;
};
