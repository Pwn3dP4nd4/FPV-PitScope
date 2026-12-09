#pragma once
#include "backend.h"

#include <QElapsedTimer>

#include <string>

#include "c5_sweep.h"
#include "serial_link.h"

class QFile;
class QTimer;

// Backend de prueba (opcion --c5): un ESP32-C5 con el firmware ESPsoup junto al RTL8812BU. Solo el analizador
// de 5,8 GHz (el de 2,4 GHz aun no, receivers::canDo): el C5 barre la banda (SWEEP, src/c5_sweep.h) unas 10 veces
// por segundo y c5::Survey lo acumula con el ritmo y la memoria del RTL8812BU (un barrido del analizador cada ~3 s).
// Sin video; los pilotos del analizador son los VTX analogicos que se reconocen por su espectro (c5::findVtx), sin
// comprobar su video.
// Que radio mide cada analizador lo decide src/receivers.h (SurveyLink, src/survey_link.h).
// Para reproducir lo que vio: con la variable de entorno KP_C5_RAW=fichero se guarda tal cual lo que manda el C5
// (lo lee c5::SweepReader, como las capturas de test/data).
// El puerto, detras de SerialLink (src/serial_link.h): QSerialPort en el escritorio, un C5 falso en las pruebas.
// Nada espera a la placa (en el navegador no se puede): la apertura es una orden cada vez, con su plazo (Step).
class C5Backend : public Backend {
    Q_OBJECT
public:
    explicit C5Backend(SerialLink *link, QObject *parent = nullptr);  // se queda con link
    QString name() const override { return QStringLiteral("c5"); }

public slots:
    void openDevice() override;
    void closeDevice() override;
    void startScan() override;
    void setScanChannels(const QVector<double> &) override {}
    void watch(double freqMHz) override;
    void stop() override;
    void startSurvey(double loMHz, double hiMHz) override;
    void stopSurvey() override;
    void setSurveyMemory(int sweeps) override;

private:
    // La apertura: buscar la placa; STOP (lo que quedara de un SWEEP anterior) y lo que llegue, se tira; y una orden
    // cada vez, hasta su respuesta o su plazo: INFO, CAPS, FWOPT? y GAIN. Ready: abierta y lista para barrer
    enum class Step { Closed, Finding, Draining, Info, Caps, FwOpt, Gain, Ready };
    struct Connection {
        Step step = Step::Closed;
        std::string buf;  // lo llegado desde la ultima orden
        QString info, caps;
    };
    bool ready() const { return conn_.step == Step::Ready; }
    static QByteArray command(Step step);   // la orden de un paso de la apertura
    static std::string replyKey(Step step);  // la primera palabra de su respuesta
    static QString firmwareHelpUrl();         // como instalar ESPsoup: la seccion del README en el idioma de la app
    void onLinkOpened(SerialLink::Open result);
    void ask(Step step);                     // manda su orden y espera (sin bloquear) la respuesta
    void openingData(const QByteArray &data);
    void openingTimeout();
    void answered(const QString &reply);     // la respuesta del paso en curso ("" si no llego): el siguiente
    void openFailed(const QString &error);   // cierra y lo dice a la ventana
    void finishOpen();
    void onReadyRead();
    void onLost();
    void nextSweep();
    void endSurvey();  // deja de barrer (y para el barrido en curso)
    void emitStatus();
    void emitSurvey();

    SerialLink *link_;
    Connection conn_;
    QTimer *openTimer_ = nullptr;  // el plazo del paso de la apertura en curso
    QTimer *watchdog_ = nullptr;  // un barrido que no acaba (ERR, bytes perdidos): se pide otro
    QString firmware_;            // FWOPT?
    c5::SweepReader reader_;
    c5::Survey survey_;
    QElapsedTimer lastEmit_;
    int memory_ = fpv::SurveyGrid::kMemory;
    int f0_ = 0, f1_ = 0;      // centros del primer y el ultimo paso (MHz)
    bool surveying_ = false;   // el analizador esta en marcha
    bool sweeping_ = false;    // hay un SWEEP en curso en el C5
    int discard_ = 0;          // barridos parados (STOP) cuyo final aun ha de llegar: no se acumulan
    QString air_;              // los VTX del ultimo aviso en el log ("R1 5658"): se avisa cuando cambian
    QFile *raw_ = nullptr;     // KP_C5_RAW
};
