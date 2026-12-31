#pragma once
#include "backend.h"

#include <QElapsedTimer>

#include <memory>
#include <optional>
#include <string>

#include "c5_sweep.h"
#include "c5_video.h"
#include "h264_decoder.h"
#include "serial_link.h"

class QFile;
class QTimer;

// Un ESP32-C5 con el firmware ESPsoup, junto al RTL8812BU si esta enchufado (setMissing).
// El analizador de 5,8 GHz
// (el de 2,4 GHz aun no, receivers::canDo): el C5 barre la banda (SWEEP, src/c5_sweep.h) unas 10 veces por segundo y
// c5::Survey lo acumula con el ritmo y la memoria del RTL8812BU (un barrido del analizador cada ~3 s). Los pilotos
// del analizador son los VTX analogicos que se reconocen por su espectro (c5::findVtx), sin comprobar su video.
// Y el video analogico en blanco y negro (si el firmware tiene DEMODFM): el C5 lo demodula y manda sus lineas (VFM,
// src/c5_video.h), de 48 pixeles. Escanear es barrer la banda unas veces y ver el VTX mas fuerte.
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
    // Sin placa enchufada, si se avisa (si no, opened sin texto). Silent: junto al RTL8812BU, con un Conectar para los
    // dos. SayIfAsked: la web, con un Conectar para cada uno (setUserAsked)
    enum class Missing { Say, SayIfAsked, Silent };
    void setMissing(Missing m) { missing_ = m; }

public slots:
    void setUserAsked(bool on) override {  // solo entonces se reinicia una placa desconocida o se pregunta cual
        userAsked_ = on;
        link_->setMayAsk(on);
    }
    void openDevice() override;
    void closeDevice() override;
    void startScan() override;
    void setScanChannels(const QVector<double> &, const QVector<double> &) override {}
    void watch(double freqMHz) override;
    void stop() override;
    void setVideoDetail(VideoDetail d) override;  // viendo, se vuelve a pedir el video
    void setColorVideo(bool on) override;  // igual, si cambia lo que se pide (sin VFMCOLOR, siempre sin color)
    void startSurvey(double loMHz, double hiMHz) override;
    void stopSurvey() override;
    void setSurveyMemory(double seconds) override;

private:
    // La apertura: buscar la placa; STOP (lo que quedara de un SWEEP anterior) y lo que llegue, se tira; y una orden
    // cada vez, hasta su respuesta o su plazo: INFO, CAPS, P4? (solo si
    // el C5 va por SDIO: Bridge), FWOPT? y GAIN. Ready: abierta y lista para barrer
    // Booting: sin respuesta a INFO, se reinicio por el USB y arranca (lo que imprime se tira)
    enum class Step { Closed, Finding, Draining, Booting, Info, Caps, Bridge, FwOpt, Gain, Ready };
    struct Connection {
        Step step = Step::Closed;
        std::string buf;  // lo llegado desde la ultima orden
        QString info, caps;
        bool reset = false;  // ya se reinicio una vez en esta apertura
    };
    Missing missing_ = Missing::Say;
    bool userAsked_ = false;
    bool ready() const { return conn_.step == Step::Ready; }
    // Lo que hace la placa, una cosa cada vez: el analizador, un escaneo o el video
    enum class Job { Idle, Survey, Scan, Video };
    // Viendo un canal: su frecuencia, el ultimo estado del C5 (c5::kVideoLocked...) y las imagenes por segundo
    struct Watch {
        double mhz = 0;
        unsigned st = 0;
        std::optional<double> offMHz;  // cuanto se aparta el VTX, de la ultima trama enganchada (offAt)
        QElapsedTimer offAt;
        QElapsedTimer offLogged;  // la ultima vez que se apunto en el registro (kOffLogMs)
        QElapsedTimer since;  // desde la primera imagen
        int pictures = 0;
    };
    static QByteArray command(Step step);   // la orden de un paso de la apertura
    static std::string replyKey(Step step);  // la primera palabra de su respuesta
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
    // para lo que haga la placa (un SWEEP o el VFM en curso); si era el analizador, surveyStopped (tellSurvey)
    void endJob(bool tellSurvey = true);
    // abriendo, sin respuesta a INFO: si es de las nuestras (knownBoard) o lo pide el usuario, se reinicia una vez
    // (Step::Booting) y se pregunta otra
    void resetBoard();
    // una orden a la placa; tras parar el video o un barrido a medias, cuando la placa ya lo ha parado (holdTimer_)
    void send(const QByteArray &line);
    void startSweeps(Job job, double loMHz, double hiMHz, int perSurvey);
    bool canWatch();  // el firmware tiene video (DEMODFM); si no, lo dice
    void sweepsArrived(const QByteArray &data);
    void finishScan();
    void videoArrived(const QByteArray &data);
    // lo que se pide a la placa: con el puente, la detallada o los 256 px en JPEG; si no, las lineas del C5
    bool fullVideo() const { return p4Color_ && detail_ == VideoDetail::Full; }
    const char *fullCommand() const { return h264_ ? c5::kBridgeH264 : c5::kBridgeColor; }  // la detallada, al puente
    bool jpegVideo() const { return jpeg_ && detail_ != VideoDetail::Smooth && !fullVideo(); }
    bool bridgeFailed();  // la placa no puede con lo pedido al puente: se pide lo siguiente (true)
    void unpackField(c5::VideoFrame &f);  // un campo en JPEG gris, a sus lineas
    void addColorField(const c5::CodedField &f);  // uno en color; con su pareja, a la ventana
    QImage unpackH264(const c5::CodedField &f);   // nula: no se pudo
    bool h264Failed();  // no sale ninguna imagen de los campos en H.264: se piden en JPEG (true)
    void showPicture(const c5::Image &g);
    void emitStatus();
    void emitSurvey();

    SerialLink *link_;
    Connection conn_;
    QTimer *openTimer_ = nullptr;  // el plazo del paso de la apertura en curso
    QTimer *watchdog_ = nullptr;  // un barrido que no acaba (ERR, bytes perdidos): se pide otro
    // activo: el video o un barrido a medias se acaba de parar y las ordenes esperan en held_ (al acabar, o al llegar
    // el END SWEEP del barrido parado: releaseHeld)
    QTimer *holdTimer_ = nullptr;
    QByteArray held_;
    void releaseHeld();  // lo que esperaba, a la placa
    QString firmware_;            // FWOPT?
    bool video_ = false;          // el firmware tiene DEMODFM (CAPS)
    bool color_ = false;          // y VFMCOLOR: el video en color (ESPsoup 0.7.1)
    bool compressed_ = false;     // y VFMZ: las lineas comprimidas (pitscope-c5)
    bool fast_ = false;           // y ademas VFMBS: mas pixeles por linea (c5::videoCommand)
    bool jpeg_ = false;           // delante hay un puente ESP32-P4 con P4JPEG: en nitido, 256 px en JPEG
    bool p4Color_ = false;        // y con P4RAW, y el C5 con VFMRAW: la detallada
    bool h264_ = false;           // y con P4H264, y aqui se puede descomprimir: la detallada, en H.264
    // Los campos en H.264 del video en curso: que campos valen, el decodificador de cada flujo (se crean con el primer
    // campo, para su tamano) y los seguidos que no se pudieron descomprimir
    struct H264Fields {
        c5::H264Gate gate;
        std::unique_ptr<H264Decoder> decoder[2];
        int width = 0, height = 0;
        int failed = 0;
    };
    H264Fields h264Fields_;
    VideoDetail detail_ = VideoDetail::Sharp;
    bool colorWanted_ = true;     // setColorVideo
    bool colorVideo() const { return color_ && colorWanted_; }  // lo que se pide en el VFM
    c5::SweepReader reader_;
    c5::VideoReader videoReader_;
    c5::Picture picture_;
    c5::FieldPair fields_;
    Watch watch_;
    QElapsedTimer lastStatus_;
    c5::Survey survey_;
    QElapsedTimer lastEmit_;
    double memory_ = fpv::SurveyGrid::kMemoryS;
    QElapsedTimer surveyClock_;  // desde startSweeps: cuando llega cada barrido (c5::Survey::add)
    int f0_ = 0, f1_ = 0;      // centros del primer y el ultimo paso (MHz)
    Job job_ = Job::Idle;
    int scanned_ = 0;          // barridos del escaneo en curso
    bool sweeping_ = false;    // hay un SWEEP en curso en el C5
    int discard_ = 0;          // barridos parados (STOP) cuyo final aun ha de llegar: no se acumulan
    QString air_;              // los VTX del ultimo aviso en el log ("R1 5658"): se avisa cuando cambian
    QFile *raw_ = nullptr;     // KP_C5_RAW
};
