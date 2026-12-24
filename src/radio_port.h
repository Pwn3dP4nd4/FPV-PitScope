#pragma once
#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QString>

// La radio del RTL8812BU que corre fuera de la app, para WebRadioBackend (src/web_radio_backend.h): en el navegador, un
// Worker con fpv::Radio (web/radio); en las pruebas, una falsa (test/web_radio_backend_test.cpp). Las ordenes y lo que
// cuenta, en web/radio/radio_web.cpp. Todo es asincrono: nada espera.
class RadioPort : public QObject {
    Q_OBJECT
public:
    // NotFound: ningun adaptador con permiso (o el usuario no eligio). Unsupported: un navegador sin WebUSB
    enum class Open { Ok, NotFound, Unsupported, Failed };
    Q_ENUM(Open)
    enum class Stage { Usb3, Starting };  // por donde va la apertura: pasar a USB 3, arrancar el chip (~5 s)
    Q_ENUM(Stage)
    enum class Picture { Video, Shot };  // el video que se ve, o el de un piloto durante el analisis
    Q_ENUM(Picture)
    using QObject::QObject;

    // Al acabar, openFinished. mayAsk: puede preguntar al usuario que adaptador (viene de su clic)
    virtual void open(bool mayAsk) = 0;
    virtual void close() = 0;
    virtual void send(const QByteArray &command) = 0;

signals:
    void openFinished(RadioPort::Open result, const QString &why);
    void stage(RadioPort::Stage s);
    void event(const QByteArray &json);  // {"ev":"status"|"survey"|"reply",...}
    void picture(RadioPort::Picture kind, const QImage &image, double mhz, double snrDb);  // mhz y snrDb, de un Shot
    void plugged();  // se ha enchufado un adaptador que ya tenia permiso
};
