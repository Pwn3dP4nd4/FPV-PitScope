#pragma once
#include <QWidget>

#include "receivers.h"

class QComboBox;
class QLabel;

// Elegir con que radio mide un analizador (o con cual se ve el video, Task::Video): Auto (src/receivers.h), el
// RTL8812BU o el ESP32-C5. Se guarda en el .ini
// (appSettings, la clave que se le da). Solo se ve si hay entre que elegir (el RTL y un C5 enchufado); la radio que no
// puede hacer esa tarea (receivers::canDo) sale sin poder elegirse. El control (objectName "receiver") lo usan las
// pruebas.
class ReceiverPicker : public QWidget {
    Q_OBJECT
public:
    ReceiverPicker(receivers::Task task, const char *settingsKey, QWidget *parent = nullptr);
    receivers::Prefer prefer() const;
    void setPrefer(receivers::Prefer p);  // como si lo eligiera el usuario: se guarda y avisa (changed)
    // midiendo con esa radio (None: parado): no se cambia a mitad de un analisis y se dice con cual mide
    void setMeasuring(receivers::Receiver r);

signals:
    void changed(receivers::Prefer p);

protected:
    void changeEvent(QEvent *e) override;

private:
    void retranslate();

    receivers::Task task_;
    QLabel *label_, *measuring_;
    QComboBox *combo_;
    receivers::Receiver on_ = receivers::Receiver::None;
};
