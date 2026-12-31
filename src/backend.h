#pragma once
#include <QImage>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>

#include "video_system.h"

struct Pilot {
    double freqMHz = 0;
    double snrDb = 0;
    QString name;   // canal estandar ("R4"), vacio si no coincide
    QString stdName;  // NTSC / PAL
    int ageS = 0;   // segundos desde el ultimo barrido que lo vio
    // Senal digital (con video, solo las de HDZero): "hdzero", "hdzero_narrow", "dji" o "digital"; vacio = video analogico
    QString digital;
    double bwMHz = 0;  // ancho ocupado de la senal digital
    // La GUI (chnames::apply, src/channel_names.h): los canales estandar que puede ser ("R5", "A4"...), primero
    // name; vacia si solo uno. nameChosen: el usuario dijo cual es el suyo. Como se muestra: chnames::resolved()
    QStringList altNames;
    bool nameChosen = false;
    QString airId;  // el analizador: quien es de un barrido a otro ("mio" va con ella), src/air_ids.h
    bool isDigital() const { return !digital.isEmpty(); }
    VideoSystem system() const {
        if (!isDigital()) return VideoSystem::Analog;
        if (digital.startsWith(QLatin1String("hdzero"))) return VideoSystem::HDZero;  // ancho o estrecho
        return digital == QLatin1String("dji") ? VideoSystem::Dji : VideoSystem::OtherDigital;
    }
};

// Resumen de fpv::Radio::status_json() para la GUI.
// Lo que hace la radio ("mode" de fpv::Radio::status_json; el C5 lo da igual). Unknown: un modo que esta app no
// conoce (se lee en radio::parseStatus)
enum class RadioMode { Idle, Scan, Watch, Test, Unknown };
// recibe el flujo del adaptador (y puede atascarse): viendo un canal o escaneando
inline bool streaming(RadioMode m) { return m == RadioMode::Watch || m == RadioMode::Scan; }

// La imagen de un ESP32-C5: fluida (casi todas las lineas), nitida (mas pixeles por linea) o detallada (la decodifica un
// ESP32-P4 entre el C5 y el USB: en color y con todas las lineas, pero menos imagenes por segundo)
enum class VideoDetail { Smooth, Sharp, Full };

struct RadioStatus {
    bool open = false;
    bool usb3 = false;
    QString chip;
    bool fullDetail = false;  // puede con VideoDetail::Full
    RadioMode mode = RadioMode::Idle;
    QString rxState, rxError;
    double watchMHz = 0;
    double msps = 0;
    bool fallback = false;
    double snrDb = -1;
    int scanStep = 0, scanSteps = 0;
    bool locked = false;
    double lock = 0;
    QString videoStd;
    double fps = 0;
    bool colour = false;
    std::optional<double> offMHz;  // cuanto por encima de watchMHz esta el VTX; sin imagen enganchada, no se sabe
    qint64 atMs = 0;               // cuando se leyo (reloj monotono)
    quint64 dropped = 0, restarts = 0;
    // viendo HDZero (fpv::VideoKind::Hdzero): locked es que llegan imagenes; su EVM (mas negativo, mejor) y los bancos
    // que wifi-sdr entrego tarde y los trozos de banco (de 4 cada uno) que no llegaron y van a ceros (RxStatus)
    bool hdzero = false;
    double evmDb = 0;
    bool unsupported = false;  // el VTX dice que esta en un modo que no se decodifica (videoStd: cual)
    double rate = 0;           // fotogramas por segundo de su modo de video; 0: no se sabe
    quint64 lateBanks = 0, missingPackets = 0;
};

// Analizador de canales: el espectro acumulado (fpv::SurveyBin), en dB sobre el suelo de ruido
struct SpectrumPoint {
    double mhz = 0;
    float meanDb = 0, peakDb = 0, duty = 0;
    // cuando se midio por ultima vez (fpv::SurveyBin::seq): crece con cada paso del barrido; el analizador lo usa
    // para mostrar que parte del espectro se acaba de refrescar
    quint32 seq = 0;
    // el pico de la ultima pasada sola (fpv::SurveyBin::last_peak_db): la cascada (las rafagas se ven y nada se queda,
    // como en peakDb, el de los ultimos segundos)
    float lastPeakDb = 0;
    // la media de la ultima pasada sola (fpv::SurveyBin::last_mean_db): la linea de "ahora" de la grafica
    float lastMeanDb = 0;
};
// Una imagen del video de un piloto analogico, de la comprobacion de su video durante el analisis
// (Backend::setSurveyShots; fpv::SurveyShot): el ultimo campo que saco el decodificador
struct PilotShot {
    double freqMHz = 0;
    float snrDb = 0;  // la SNR de su senal en ese paso
    QImage image;     // 720x484 (NTSC) / 720x576 (PAL), RGBX8888
};
struct SurveyData {
    QVector<SpectrumPoint> bins;  // por frecuencia, cada 156.25 kHz
    QVector<Pilot> pilots;        // lo que hay en el aire (analogicos y digitales)
    int sweeps = 0;               // barridos completos hasta ahora
    QVector<PilotShot> shots;     // imagenes nuevas desde la actualizacion anterior (setSurveyShots)
    // receptor saturado (fpv::Radio::survey_health): el suelo de la banda (dB, unidades de la FFT; 0 = no se sabe:
    // el ESP32-C5 no lo da) y los pasos (MHz del centro) que recortan, medidos con menos ganancia
    double floorDb = 0;
    QVector<double> clippedMHz;
};

Q_DECLARE_METATYPE(Pilot)
Q_DECLARE_METATYPE(SurveyData)
Q_DECLARE_METATYPE(RadioStatus)

// Interfaz entre la GUI y la radio. Vive en un QThread propio: los slots bloqueantes (openDevice tarda ~5 s
// en arrancar el chip) no congelan la ventana. Los signals llegan a la GUI en cola (QueuedConnection).
class Backend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~Backend() override = default;
    virtual QString name() const = 0;

    // Control de flujo de video (thread-safe, llamada directa, no slot): la GUI avisa al pintar cada frame;
    // el backend descarta frames mientras haya demasiados en cola (el ultimo gana, el DSP nunca espera).
    void frameConsumed() { if (inFlight_.fetch_sub(1) <= 0) inFlight_.store(0); }
    static inline std::atomic<int> gatedFrames{0};  // descartados por ir la GUI retrasada (medidas)

    // Derivacion de TODOS los fotogramas, antes del control de flujo de la GUI (grabacion de video: aunque la
    // ventana vaya retrasada no se pierde ninguno). Se llama en el hilo del decodificador; thread-safe. Al
    // volver de setFrameTap({}) ya no hay ninguna llamada en curso al anterior.
    using FrameTap = std::function<void(const QImage &frame, qint64 producedNs)>;
    void setFrameTap(FrameTap tap) {
        std::lock_guard<std::mutex> l(tapMu_);
        tap_ = std::move(tap);
        tapOn_.store(bool(tap_), std::memory_order_release);
    }
protected:
    bool tapActive() const { return tapOn_.load(std::memory_order_acquire); }
    void tapFrame(const QImage &img, qint64 producedNs) {
        std::lock_guard<std::mutex> l(tapMu_);
        if (tap_) tap_(img, producedNs);
    }
    bool reserveFrame() {
        if (inFlight_.load() >= 2) {
            gatedFrames.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        inFlight_.fetch_add(1);
        return true;
    }
private:
    std::atomic<int> inFlight_{0};
    std::mutex tapMu_;
    FrameTap tap_;
    std::atomic<bool> tapOn_{false};

public slots:
    // antes de openDevice: lo ha pedido el usuario (Conectar), no se conecta sola al abrir la app
    virtual void setUserAsked(bool on) { Q_UNUSED(on); }
    virtual void openDevice() = 0;            // abrir el adaptador (bloqueante)
    virtual void closeDevice() = 0;
    virtual void startScan() = 0;             // barrer 5.8 GHz; al terminar sintoniza el piloto mas fuerte
    // canales a escanear (MHz): analogicos y donde buscar HDZero (scan_plan_for); los dos vacios = todos
    virtual void setScanChannels(const QVector<double> &mhz, const QVector<double> &hdzeroMHz) = 0;
    virtual void watch(double freqMHz) = 0;   // decodificar un piloto
    // decodificar HDZero en la frecuencia de su canal (chnames::hdzeroWatchMHz). Sin radio (demo):
    // como watch()
    virtual void watchHdzero(double freqMHz) { watch(freqMHz); }
    virtual void stop() = 0;                  // volver a reposo (sin streaming)
    virtual void setWatchRate(int rateSel) { Q_UNUSED(rateSel); }  // 1 = 40 MS/s, 2 = 20 MS/s
    virtual void setGain(double db) { Q_UNUSED(db); }             // < 0 = AGC
    // Solo el ESP32-C5; por defecto, nitido. Si la placa no puede con Full (RadioStatus::fullDetail), nitido
    virtual void setVideoDetail(VideoDetail d) { Q_UNUSED(d); }
    // Solo el ESP32-C5: en color, si su firmware lo tiene (VFMCOLOR), o en blanco y negro; por defecto, en color
    virtual void setColorVideo(bool on) { Q_UNUSED(on); }
    virtual void record(double seconds, const QString &prefix) { Q_UNUSED(seconds); Q_UNUSED(prefix); }
    // Analizador de canales: barrer lo..hi MHz sin parar (sin ver video) hasta stopSurvey(); surveyUpdated()
    // varias veces por segundo, a medio barrido o no
    virtual void startSurvey(double loMHz, double hiMHz) { Q_UNUSED(loMHz); Q_UNUSED(hiMHz); }
    virtual void stopSurvey() {}
    // Analizador: cuantos segundos recuerda (media deslizante); se aplica al momento
    virtual void setSurveyMemory(double seconds) { Q_UNUSED(seconds); }
    // Analizador: imagenes (SurveyData::shots) de los pilotos analogicos dentro de estas bandas (MHz, de..a: los
    // canales fijados de la carrera) al comprobar su video; vacio, ninguna. Cuesta algo de CPU y alarga esas
    // comprobaciones (fpv::Radio::set_survey_shots). Las pide el seguimiento de carrera
    virtual void setSurveyShots(const QVector<QPair<double, double>> &bands) { Q_UNUSED(bands); }

signals:
    void opened(bool ok, const QString &error);
    // 720x484 (NTSC) / 720x576 (PAL), RGBX8888; producedNs = perf_now_ns() al tenerlo el backend
    void frameReady(const QImage &frame, qint64 producedNs);
    void pilotsChanged(const QVector<Pilot> &pilots);
    void statusChanged(const RadioStatus &status);
    void message(const QString &text);        // linea para la barra de estado / log
    void lost(const QString &text);           // adaptador desenchufado: se reconecta solo al volver
    void surveyUpdated(const SurveyData &data);
    void plugged();  // el navegador: se ha enchufado una radio que ya tenia permiso (WebRadioBackend)
    // El analizador se ha parado: una respuesta por cada stopSurvey() (aunque ya estuviera parado) y una cuando otra
    // orden (escanear, ver un canal, adaptador perdido) para un analisis en marcha
    void surveyStopped();
};
