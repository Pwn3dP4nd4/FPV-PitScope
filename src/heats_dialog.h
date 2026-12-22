#pragma once
// Ventana para editar los pilotos y las mangas guardadas (src/heats.h): a la izquierda los pilotos, a la derecha las
// mangas y, debajo, la elegida (cada piloto con su canal). Trabaja sobre una copia: quien la abre guarda roster() si
// se acepta. Las reglas (nombres, sin repetir piloto ni canal en una manga) son las de heats::
#include <QDialog>

#include "heats.h"
#include "pilot_log.h"

class QBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QHBoxLayout;
class QPushButton;
class QTableWidget;

class HeatsDialog : public QDialog {
    Q_OBJECT
   public:
    // log: el historial de los pilotos (src/pilot_log.h), para verlo desde aqui
    explicit HeatsDialog(const heats::Roster &r, const pilotlog::Log &log = {}, QWidget *parent = nullptr);
    void setNotice(const QString &text);  // abajo, donde los errores (lo guardado no se pudo leer)
    heats::Roster roster() const { return roster_; }
    // la direccion de RotorHazard con su plugin (src/rotorhazard.h), como se escribio; vacia: no se usa. Al aceptar
    // se comprueba: una que no vale no se acepta
    void setRotorHazard(const QString &address);
    QString rotorHazard() const;

   private:
    QWidget *buildPilots();
    QWidget *buildHeats();
    QHBoxLayout *buildRotorHazard();
    void tryAccept();
    void showPilots();
    void showHeats();
    void showLineup();  // la manga elegida
    void pilotEdited(QListWidgetItem *it);
    void heatEdited(QListWidgetItem *it);
    void addToHeat();
    void slotChanged(int row, const QString &pilotId, const QString &pin);  // un cambio en la fila de la manga
    QString currentHeat() const;
    QString freeChannel(const heats::Heat &h) const;  // el primero sin usar en la manga, Raceband primero
    void say(const QString &error);  // un cambio no aceptado, y por que; vacio: nada que decir

    heats::Roster roster_;
    pilotlog::Log log_;
    QPushButton *pilotHistory_ = nullptr;
    QListWidget *pilots_ = nullptr, *heats_ = nullptr;
    QTableWidget *lineup_ = nullptr;
    QPushButton *removePilot_ = nullptr, *removeHeat_ = nullptr, *addToHeat_ = nullptr, *removeFromHeat_ = nullptr;
    QLabel *error_ = nullptr;
    QLineEdit *rotorHazard_ = nullptr;
    QBoxLayout *buttonRow() const;
    bool portrait_ = false;  // un movil en vertical: las mangas debajo de los pilotos y un boton por linea
    QStringList channels_;  // los que se pueden elegir, como heats::pinOf ("R1", "hdz:R1")
};
