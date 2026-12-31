#pragma once
#include "backend.h"
#include "nav_bar.h"
#include "pinned_channels.h"
#include "receivers.h"
#include "survey_link.h"
#include "tuning_hint.h"
#include <QDateTime>
#include <QHash>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QStringList>
#include <QThreadPool>

#include <functional>
#include <vector>

class QAction;
class QBoxLayout;
class QHBoxLayout;
class QVBoxLayout;
class QActionGroup;
class QListWidget;
class QScrollBar;
class QListWidgetItem;
class QMenu;
class QPushButton;
class QToolButton;
class QComboBox;
class QLabel;
class QSettings;
class QStackedWidget;
class WifiScanner;
class QTimer;
class ActionButton;
class ChannelAnalyzer;
class ElrsAnalyzer;
class QJsonObject;
class VideoWidget;
class VideoRecorder;
class ReceiverPicker;
class VideoMosaic;
class UpdateBanner;
class ChannelPicker;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // backend: el RTL8812BU (o la demo); c5s: un C5Backend por cada placa ESP32-C5 que pueda haber (se buscan al
    // conectar; en la demo, ninguno). Sin backend (la version web), solo el C5: lo que se conecta es el, y solo queda
    // el analizador de 5,8 GHz
    // buttons: con un boton para todas las radios, o uno por radio (en el navegador, cada una pide su permiso y un
    // clic solo vale para uno). Se dice al crearla: cambia lo que puede medir la ventana, que aqui recibe su tamano
    enum class Connect { All, PerRadio };
    explicit MainWindow(Backend *backend, const QList<Backend *> &c5s = {}, Connect buttons = Connect::All);
    ~MainWindow() override;
    void setRate(int rateSel);  // 1 = 40 MS/s, 2 = 20 MS/s (no se guarda: opcion de linea de comandos)
    // los nombres de las redes WiFi de los dos analizadores: la tarjeta del equipo (src/main.cpp); sin esto, ninguno
    void setWifiScanner(WifiScanner *s);
    // la app se ha vuelto a abrir (src/instance_link.h): esta ventana, al frente (sin salir de pantalla completa), y
    // por que ha aparecido. En Wayland, solo si le han pasado el permiso de activacion (main.cpp); si no, el
    // escritorio la marca como que pide atencion
    void bringToFront();

    // Arranque: conecta si el ajuste "Conectar el adaptador al abrir" esta activo (por defecto) o si se pidio
    // por linea de comandos. Con watchMHz > 0 (ese canal) o forceScan, se abre en Video; si no, en Canales, y el
    // ultimo canal visto o el escaneo esperan a la primera vez que se entra en Video (la radio no trabaja sin verse).
    void startup(bool autoConnect, double watchMHz, bool forceScan);
    // Se ha enchufado una placa ya autorizada (la version web: el navegador lo avisa, webSerialOnPlug): como al
    // abrir, si no esta ya conectada o conectandose
    void boardPlugged();
    void toggleFullScreen();
    bool videoFullScreen() const { return videoFullScreen_; }  // solo el video (en el navegador, la ventana siempre)
    // Hay una version nueva (updates::Checker y updates::Updater, en main.cpp; la web avisa por su cuenta): un aviso
    // arriba con sus novedades (Markdown). installable: ya descargada, Actualizar la pide (updateRequested); si no,
    // Descargar abre la pagina de la release
    void offerUpdate(const QString &version, const QString &notes, bool installable);
    // Opciones > Buscar versiones nuevas (se guarda; marcada por defecto)
    bool checkUpdates() const;

signals:
    void openAsked(bool byUser);  // justo antes de requestOpen (Backend::setUserAsked)
    void requestOpen();
    void requestClose();
    void requestScan();
    void requestScanChannels(const QVector<double> &mhz, const QVector<double> &hdzeroMHz);
    void requestWatch(double freqMHz);
    void requestWatchHdzero(double freqMHz);
    void requestStop();
    void requestWatchRate(int rateSel);
    void requestGain(double db);
    void requestRecord(double seconds, const QString &prefix);
    void updateRequested();             // Actualizar: main.cpp cierra la app, la instala y la vuelve a abrir
    void checkUpdatesChanged(bool on);  // Opciones > Buscar versiones nuevas
    void racingChanged(bool racing);
    // solo el video, o se sale (toggleFullScreen): la web pide tambien la pantalla completa del navegador
    void videoFullScreenChanged(bool on);  // la del analizador (ChannelAnalyzer::racingChanged): la web la pasa a la pagina

protected:
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;  // ordenador o movil, en vertical o en horizontal (setShape)

private:
    enum class Screen { Idle, Connecting, Ready, Error, Lost };
    // ---- el constructor, por partes ----
    QWidget *buildAlert();
    void updateAlert();
    QWidget *buildVideoPage();
    QWidget *buildTuningHint();
    void updateTuningHint();
    void forgetTuning();  // los 5 s del aviso de sintonia empiezan otra vez
    void buildPages();
    QWidget *buildSide();
    ChannelPicker *buildChannelPicker();
    QWidget *buildDevBox();
    void setupVideo();
    void connectBackend(Backend *backend);
    void connectRequests();
    void toVideo(const std::function<void(Backend *)> &order);  // una orden a la radio del video (en su hilo)
    void connectControls();
    void showSection(Section s);
    void startPendingVideo();
    void buildMenus();
    void buildFileMenu();
    void buildViewMenu();
    void buildThemeMenu();
    void updateIcons();
    QIcon dvrIcon() const;
    void buildOptionsMenu();
    void buildLanguageMenu();
    void setupShortcuts();  // los de Video: F / F11 / Esc / O / M / S / R / Av Pag / Re Pag
    void retranslate();  // todos los textos visibles; se llama al crear y al cambiar de idioma
    void updatePlaceholder();
    void updateConnection();
    QString connectText() const;
    void connectAdapter(bool userInitiated);
    void showRadiosMenu(const QPoint &at);  // el enchufe de la barra: conectar o desconectar cada receptor
    void disconnectRadio(Backend *b);
    bool anyRadio(receivers::RadioState s) const;
    void showOpenError(const QString &err);
    void showConnecting();
    void connectOnly(Backend *b);  // esa radio, porque el usuario la ha pedido
    void onOpened(bool ok, const QString &err);
    void onLost(const QString &msg);
    void onPilots(const QVector<Pilot> &p);
    void onStatus(const RadioStatus &s);
    // la fila de un piloto: su texto sin la SNR (NameRole) y la SNR, de su escaneo o, si se ve, la de ahora
    static constexpr int NameRole = Qt::UserRole + 20;  // despues de los de PilotDelegate
    static void setPilotSnr(QListWidgetItem *it, double snrDb);
    void showWatching(const RadioStatus &s);  // la tarjeta de lo que se ve: resaltada y con la SNR de ahora
    // Que pilotos se listan: los analogicos y HDZero (ancho o estrecho) siempre; las demas digitales (DJI...), sin
    // imagen y sin probar con equipos reales, solo en el modo experimental
    bool listed(const Pilot &p) const;
    const Pilot *digitalPilotAt(double mhz) const;  // la digital listada en esa frecuencia, si la hay
    void watchPilot(double mhz);  // clic en un piloto: HDZero con su decodificador, si no watch()
    void stepPilot(int step);     // Av Pag / Re Pag en Video: ve el piloto siguiente / anterior de la lista
    void rewatch();               // otra vez lo que se ve (tras cambiar tasa o ganancia): HDZero o analogico
    void watchChannel(const QString &name, double mhz, bool hdzero);  // el canal manual (src/channel_picker.h)
    // Los canales fijados (src/pinned_channels.h): arriba de la lista de pilotos, antes de los del escaneo
    static constexpr int PinKeyRole = Qt::UserRole + 21;  // su clave ("hdz:R1"); vacia en un piloto
    void clearPilots();  // la lista sin pilotos: solo los fijados
    void togglePin(const pinned::Channel &c);
    void showPinnedMenu(const pinned::Channel &c, const QPoint &globalPos);  // clic derecho en uno: quitarlo
    // Clic derecho en un piloto que puede ser varios canales estandar: elegir cual (src/channel_names.h)
    void choosePilotChannel(double mhz, const QPoint &globalPos);
    void pilotChannelChosen(const QString &was, const QString &now);
    QString channelTag(double mhz) const;  // para nombres de fichero: "R4", o "R5-A4-F4" si no se sabe cual
    void chooseScanChannels();
    void scanChannelsChosen(const QStringList &names, bool hdzero);
    void updateScanButton();
    void sendScanChannels();  // la seleccion (y si se busca HDZero), al backend
    void showAbout();
#ifdef _WIN32
    void installDriver();  // lanza scripts/windows-driver.ps1 como administrador
#endif
    QString recordingsDir() const;
    // Capturas (PNG) y video (MP4): carpetas elegibles, por defecto Imagenes / Videos del usuario
    QString snapshotsDir() const;
    QString videosDir() const;
    QString mediaFileName(const QString &dir, const QString &ext) const;  // fpv-AAAAMMDD-HHMMSS[-R4].ext, sin pisar
    void chooseMediaDir(const char *key, bool videos);
    void takeSnapshot();
    void toggleVideoRecording();
    void onVideoRecorded(const QString &path, bool ok, bool noPicture, const QString &error, int frames, int dropped,
                         double seconds);
    void checkVideoSpace();  // grabando: parar antes de llenar el disco
    void updateMediaButtons();
    // Modo desarrollador (Opciones, se guarda): muestra muestreo, ganancia, grabar IQ y los datos tecnicos.
    // Desactivado, muestreo y ganancia vuelven a los valores por defecto (no quedan ocultos con otro valor).
    void applyDeveloperMode(bool on);
    void updateRecordButton();
    void startRecording();
    void checkRecording();
    void writeSigmfMeta(const QJsonObject &rec);  // PREFIX.sigmf-meta junto al .cs16 (inspectrum, GNU Radio, URH)

    Backend *backend_;
    QList<Backend *> c5s_;  // las placas ESP32-C5 (abiertas las que esten enchufadas); ninguna en la demo
    // Cada radio, como la ve la ventana: abierta o no, su ultimo estado y por que no se abrio
    struct Radio {
        receivers::RadioState state = receivers::RadioState::Closed;
        RadioStatus status;
        QString error;
    };
    QHash<const Backend *, Radio> radios_;  // cada radio, como la ve la ventana
    Radio &radio(const Backend *b) { return radios_[b]; }
    receivers::RadioState rtlState() const;
    receivers::RadioState c5State() const;  // la mejor de las placas: abierta, abriendose, cerrada (None: ninguna)
    // la placa C5 para el video (receivers::pickBoard): la de keep si puede (sin keep, la de ahora)
    Backend *videoBoard(const Backend *keep = nullptr) const;
    void resetRadios(bool opening);         // todas cerradas, o abriendose (al conectar)
    // la radio del video (receivers::videoOn; si es un C5, la placa en videoC5_): sus ordenes, su imagen y su estado;
    // de las demas, solo sus avisos
    receivers::Receiver videoOn_ = receivers::Receiver::Rtl8812bu;
    Backend *videoC5_ = nullptr;
    Backend *videoBackend() const { return videoOn_ == receivers::Receiver::Esp32c5 ? videoC5_ : backend_; }
    bool rtlVideo() const { return videoOn_ == receivers::Receiver::Rtl8812bu; }
    ReceiverPicker *videoPick_ = nullptr;  // con que radio se ve (con las dos abiertas)
    // viendo con un C5: el engranaje sobre la imagen, fluida, nitida o detallada (Backend::setVideoDetail) y en color o en
    // blanco y negro (Backend::setColorVideo), en el .ini
    QToolButton *videoSettings_ = nullptr, *fullScreenBtn_ = nullptr;
    QAction *c5Sharp_ = nullptr, *c5Smooth_ = nullptr, *c5Full_ = nullptr;
    void buildPictureChoice(QMenu *menu);
    VideoDetail pictureChosen() const;
    QAction *c5Color_ = nullptr, *c5Mono_ = nullptr;
    void sendVideoSettings();  // las dos elecciones, a la radio del video
    void buildVideoSettings();
    static QToolButton *overVideoButton(const char *name);  // redondo y translucido, sobre la imagen
    void retranslateFullScreen();  // el boton de pantalla completa dice que hace: poner o salir
    void radioOpened(Backend *b, bool ok, const QString &err);
    void radioLost(Backend *b, const QString &msg);
    // cambia a la radio que toca, si es otra (true); board: en el mosaico, la placa C5 cuya imagen se toco
    bool chooseVideoRadio(Backend *board = nullptr);
    // Ver > Mosaico: la imagen de cada radio abierta y libre a la vez (src/video_mosaic.h). La radio del video (la que
    // manda el panel) se ve en video_, resaltada; las demas, cada una en la suya (tiles_), en el orden de las radios
    // (el RTL y las placas C5): no cambian de sitio al tocarlas. Tocar una pasa a controlarla, sin parar la otra
    VideoMosaic *mosaic_ = nullptr;
    QAction *mosaicAct_ = nullptr;
    QHash<Backend *, VideoWidget *> tiles_;
    bool mosaicOn() const;
    QList<Backend *> allRadios() const;  // el RTL (si lo hay) y las placas C5, en ese orden
    bool showsTile(const Backend *b) const;  // abierta y sin analizador
    QString radioName(const Backend *b) const;
    VideoWidget *newTile(Backend *b);
    void updateMosaic();
    void controlRadio(Backend *b);
    void setMosaic(bool on);
    QList<VideoWidget *> views() const;  // video_ y las del mosaico
    void updateRadioControls();  // lo que solo sirve viendo con el RTL8812BU
    QWidget *alert_;  // sin adaptador: aviso rojo de lado a lado, en todas las secciones
    UpdateBanner *update_;  // version nueva, debajo
    QLabel *alertText_;
    QPushButton *alertBtn_, *alertC5Btn_;  // el del C5, solo con askPerRadio_
    QPushButton *alertAutoBtn_;            // el receptor elegido en el analizador no esta: ponerlo en Auto
    NavBar *nav_;
    QStackedWidget *pages_;  // una por seccion, en el orden de Section
    QWidget *side_;
    QBoxLayout *videoBody_;
    QVBoxLayout *column_;  // de arriba abajo: el aviso, la fila de la barra y las paginas, y (movil en vertical) la barra
    QHBoxLayout *navRow_;  // la barra (salvo en un movil en vertical) y las paginas
    ScreenShape shape_ = ScreenShape::Desktop;  // setShape
    QWidget *busy_;  // en Video, mientras un analizador mide: por que no hay imagen, y pararlo
    QLabel *busyText_;
    ActionButton *busyStopBtn_;
    QWidget *tuningHint_;  // en Video: el VTX parece estar en otra frecuencia, y sintonizarla
    QLabel *tuningHeat_ = nullptr, *tuningText_;
    QPushButton *tuneBtn_, *ignoreTuningBtn_;
    tuning::Hint tuning_;
    std::optional<double> vtxMHz_;  // con aviso, donde parece estar el VTX
    QList<QAction *> videoShortcuts_;  // los atajos de una tecla: solo en Video
    QWidget *devBox_;  // muestreo y ganancia (solo en modo desarrollador)
    bool devMode_ = false;
    QPushButton *scanBtn_, *stopBtn_, *recBtn_, *snapBtn_, *dvrBtn_;
    QToolButton *scanCfgBtn_;
    QStringList scanChannels_;  // nombres ("R4"); vacia = todos
    bool scanHdzero_ = true;    // buscar tambien HDZero en sus canales elegidos
    ChannelPicker *picker_;
    QVector<pinned::Channel> pinned_;
    QComboBox *rate_, *gain_;
    QListWidget *list_;
    QList<QScrollBar *> thinBars_;  // las de la lista de pilotos y las paginas: finas en un movil (setShape)
    QLabel *info_, *pilotsLabel_, *rateLabel_, *gainLabel_;
    VideoWidget *video_;
    QMenu *viewMenu_ = nullptr;
    QAction *aspectSection_ = nullptr, *aspectActs_[3] = {}, *cropAct_ = nullptr, *fullScreenAct_ = nullptr;
    QMenu *themeMenu_ = nullptr;
    QAction *themeActs_[3] = {};  // sistema, claro, oscuro (theme::Theme)
    QAction *colourBlindAct_ = nullptr;
    void setColourBlindColours(bool on);
    QMenu *fileMenu_ = nullptr, *optMenu_ = nullptr, *langMenu_ = nullptr, *helpMenu_ = nullptr;
    QAction *snapAct_ = nullptr, *dvrAct_ = nullptr;
    QMenu *snapDirMenu_ = nullptr, *videoDirMenu_ = nullptr;
    QAction *snapDirOpenAct_ = nullptr, *snapDirChangeAct_ = nullptr, *videoDirOpenAct_ = nullptr, *videoDirChangeAct_ = nullptr;
    QAction *recDirAct_ = nullptr, *logDirAct_ = nullptr, *shortcutAct_ = nullptr, *driverAct_ = nullptr, *quitAct_ = nullptr;
    QAction *devModeAct_ = nullptr;
    ChannelAnalyzer *analyzer_ = nullptr;  // analizador de 5,8 GHz (video)
    ElrsAnalyzer *elrs_ = nullptr;         // analizador de 2,4 GHz (ELRS)
    // uno de los dos analizadores ha empezado o parado: el otro deja el barrido; sin video mientras alguno barre
    void analyzerRunning(QObject *who, bool on);
    // lo que esta en marcha aparte de ese analizador (el otro, con su radio; el video), para que elija radio
    SurveyLink::Others runningBesides(const QObject *who) const;
    void hideRtlOnly();  // sin RTL8812BU: las secciones y las opciones que solo sirven con el
    void ignorePageSizes();  // que las paginas anchas no impidan estrechar la ventana (un movil)
    void hidePlatformOnly();  // las opciones que no sirven en esta plataforma (el navegador)
    void setShape(ScreenShape s);
    void updateStatusBar();  // en un movil, solo con un mensaje
    void showConnectionMessage(const QString &why);
    void fitPortraitVideo();  // en vertical, la imagen tan alta como su forma a todo el ancho, no mas  // un movil: el analizador y Video, apilados o lado a lado; la barra, abajo o al lado
    bool analyzing_ = false;               // un analizador barre con el RTL: sin escaneo ni video
    QAction *checkUpdatesAct_ = nullptr;  // buscar versiones nuevas (se guarda; solo en el escritorio)
    QAction *expModeAct_ = nullptr;  // modo experimental (se guarda): las demas digitales (listed)
    bool expMode_ = false;
    QAction *autoConnectAct_ = nullptr, *onConnectSection_ = nullptr, *resumeLastAct_ = nullptr, *scanAct_ = nullptr;
    QAction *langSystemAct_ = nullptr, *manualAct_ = nullptr, *aboutAct_ = nullptr;
    QAction *c5FirmwareAct_ = nullptr;  // Ayuda: como instalar el firmware del C5 (solo si hay C5)
    QActionGroup *langGroup_ = nullptr;
    bool open_ = false, opening_ = false, userConnect_ = false;
    Backend *asked_ = nullptr;           // la que abre connectOnly, hasta su respuesta
    const bool askPerRadio_;              // Connect::PerRadio
    // el modo de solo el video (F), no el estado de la ventana: en el navegador va siempre a pantalla completa
    bool videoFullScreen_ = false;
    Qt::WindowStates beforeFullScreen_;  // la ventana antes de la pantalla completa del video, para volver a ella
    double watching_ = 0, lastSaved_ = 0;
    double pendingWatch_ = 0;   // canal a ver al entrar en Video ya conectado (startPendingVideo)
    bool pendingScan_ = false;  // o escanear
    Screen screen_ = Screen::Idle;
    QString openError_;  // texto para Screen::Error / Screen::Lost
    RadioStatus lastStatus_;
    QVector<Pilot> pilots_;  // ultima lista recibida
    bool digitalWatch_ = false;  // viendo una senal digital: sin imagen, con un aviso en su lugar
    Pilot digitalPilot_;
    // grabacion de IQ en curso ("" = ninguna)
    static constexpr int kRecSeconds = 5;
    QString recPrefix_;
    QElapsedTimer recStarted_;
    QDateTime recStartedAt_;
    Pilot recPilot_;  // lo que se grababa (frecuencia; tipo y ancho si era una senal digital)
    QTimer *recCheck_ = nullptr;
    // grabacion de video (DVR)
    VideoRecorder *dvr_ = nullptr;
    QTimer *dvrTick_ = nullptr;  // indicador REC y tiempo en el boton
    QTimer *dvrSpace_ = nullptr;  // espacio libre mientras graba
    // Guardado de capturas PNG: pool propio para poder esperarlo al cerrar (sus tareas avisan a esta ventana)
    QThreadPool snapPool_;
};
