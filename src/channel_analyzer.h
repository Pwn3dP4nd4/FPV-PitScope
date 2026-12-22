#pragma once
#include <QColor>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QMap>
#include <QPixmap>
#include <algorithm>
#include <QFontMetrics>
#include <QVector>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <utility>

#include "air_ids.h"
#include "analyzer_style.h"  // SpanMeter
#include "backend.h"
#include "card.h"
#include "channel_advisor.h"
#include "heats.h"
#include "rotorhazard.h"
#include "race_evidence.h"
#include "race_history.h"
#include "race_monitor.h"
#include "saturation.h"
#include "screen_shape.h"
#include "survey_link.h"
#include "survey_session.h"

class ActionButton;
class Collapsible;
class ReceiverPicker;
class QBoxLayout;
class QFrame;
class QGridLayout;
class QCheckBox;
class QFont;
class QAction;
class QComboBox;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QLabel;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTimer;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;
class WaterfallView;
class WifiScanner;

// Grafica del analizador: espectro medio y picos (dB sobre el suelo), zonas con rafagas, los canales candidatos
// coloreados por interferencia, lo que ya hay en el aire y los canales recomendados (los fijados, distintos).
// Arriba, la barra de barrido: que parte del espectro se acaba de medir (SpectrumPoint::seq), brillante al refrescarse
// y apagandose hasta la siguiente pasada; donde va ahora el barrido, una franja tenue sobre la grafica.
// Clic derecho sobre una marca de canal: fijarlo o desfijarlo (pinToggled). Con el raton encima, su frecuencia; con
// dos clics (o arrastrando), cuantos MHz hay entre los dos puntos (SpanMeter).
class SpectrumView : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMinHeight = 240;
    explicit SpectrumView(QWidget *parent = nullptr);
    void setData(const SurveyData &d, const advisor::Advice &a, double loMHz, double hiMHz,
                 const QStringList &mine = {});
    // la grafica, tan alta como antes de dar a los nombres de canal sus dos franjas
    QSize sizeHint() const override { return {760, 300 + 2 * fontMetrics().height()}; }
    // el eje de MHz: desde plotLeft (el margen de los dB y de los nombres de las filas) hasta kPlotRightMargin del
    // borde derecho; la cascada (src/waterfall_view.h) usa el mismo para que los MHz caigan en la misma x
    static int plotLeft(const QFontMetrics &fm);
    // cada cuantos MHz va una etiqueta del eje (50, 100 o 200): el menor en el que labelPx (la etiqueta y su hueco)
    // cabe con pxPerMhz. En un movil, cada 50 se pisaban
    static int axisStep(double pxPerMhz, int labelPx);
    static constexpr int kPlotRightMargin = 8;
    // analisis en marcha: la barra de barrido se anima; al empezar, lo de antes se olvida
    void setScanning(bool on);
    // olvidar lo pintado (espectro, barra de barrido y retencion de picos): al empezar y con el boton Clear
    void clear();
    void setWifiNames(const WifiScanner *s) { wifiNames_ = s; }  // los nombres de las redes WiFi (o ninguno)
    // test/analyzer_logic_test.cpp (solo se ve en los pixeles de la barra): MHz (de 1 en 1) refrescados en la ultima
    // actualizacion y los ya medidos alguna vez
    QVector<int> sweepHeadForTest() const { return head_; }
    int sweepCellsForTest() const { return int(cellT_.size()); }
    // la etiqueta del cursor en mhz: "5806 MHz · R5/A4/B5" (canales cerca, src/channel_names.h) y, si hay un MHz
    // medido ahi (cells: de 1 en 1, como los pinta), "avg 12 dB · peak 20 dB"
    // con la retencion de picos (held: lo mas alto visto ahi), tambien " · max 32 dB"
    static QStringList cursorText(double mhz, const QVector<SpectrumPoint> &cells, std::optional<float> held = {});
    // retencion de picos (boton Max hold): lo mas alto visto en cada MHz, aunque ya no este. Al encenderla y al
    // empezar otro analisis, desde lo de ahora
    void setPeakHold(bool on);

signals:
    void pinToggled(const QString &name, bool hdzero);  // fijar si no lo estaba, desfijar si lo estaba
    void unpinAllRequested();

protected:
    void paintEvent(QPaintEvent *) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    std::optional<double> mhzAt(double x) const;  // los MHz en x, si cae en el eje de frecuencias
    bool isPinned(const advisor::Candidate &c) const;
    // ---- paintEvent(), por capas ----
    struct Geometry {  // ejes del pintado: x por MHz (lo..hi), y por dB (0..dbMax); filas de canales debajo
        QFontMetrics fm;
        int rowH = 0, left = 0, right = 0, barTop = 0, barH = 0, top = 0, plotBottom = 0;
        double lo = 0, hi = 1, dbMax = 40;
        double x(double mhz) const { return left + (mhz - lo) / (hi - lo) * (right - left); }
        double y(double db) const { return plotBottom - std::clamp(db, 0.0, dbMax) / dbMax * (plotBottom - top); }
        double mhz(double px) const { return lo + (px - left) / (right - left) * (hi - lo); }
    };
    void drawAxes(QPainter &p, const Geometry &g) const;
    void drawPicks(QPainter &p, const Geometry &g) const;      // los recomendados (franjas) y los fijados
    void drawSpectrum(QPainter &p, const Geometry &g) const;   // rafagas, picos y media
    void drawHold(QPainter &p, const Geometry &g) const;       // la retencion de picos
    void drawWifi(QPainter &p, const Geometry &g) const;       // las redes WiFi que recuerda el analisis
    void drawSweepBar(QPainter &p, const Geometry &g) const;   // la barra de barrido
    void drawSweepHead(QPainter &p, const Geometry &g, qint64 t) const;  // donde va ahora
    void drawAir(QPainter &p, const Geometry &g) const;        // lo que hay en el aire
    void drawChannelRows(QPainter &p, const Geometry &g) const;
    void drawCursor(QPainter &p, const Geometry &g) const;     // la frecuencia bajo el raton
    void drawSpan(QPainter &p, const Geometry &g) const;       // el medidor de ancho
    void drawWaiting(QPainter &p, const Geometry &g) const;    // "barriendo", hasta el primer dato
    SurveyData data_;              // los bins juntados de 1 en 1 MHz (se dibujan mas limpios)
    advisor::Advice advice_;
    QStringList mine_;
    double lo_ = 5640, hi_ = 5950;
    // geometria del ultimo pintado (menu contextual): eje x y filas de canales
    double left_ = 0, right_ = 1, rowsTop_ = 0, rowH_ = 0, plotBottom_ = 0;
    std::optional<double> mouseX_;  // el raton, si esta sobre la grafica
    SpanMeter meter_;
    // retencion de picos: por MHz (floor, como data_.bins), el pico mas alto desde que se encendio
    void holdPeaks();  // tras juntar data_.bins
    bool holdOn_ = false;
    QMap<int, float> held_;

    // ---- barra de barrido: por MHz (floor), el ultimo seq visto y cuando cambio (ms de sweepClock_) ----
    void trackSweep();  // tras juntar data_.bins: que celdas se han medido desde la ultima vez
    QHash<int, quint32> cellSeq_;
    QHash<int, qint64> cellT_;
    QVector<int> head_;         // las de la ultima actualizacion con algo nuevo (donde va el barrido)
    qint64 headT_ = -1;
    double periodS_ = 3;        // lo que tarda el barrido en volver a pasar por el mismo sitio (media)
    QElapsedTimer sweepClock_;
    QTimer *anim_ = nullptr;    // repinta mientras se barre (la barra se va apagando)
    bool scanning_ = false;
    const WifiScanner *wifiNames_ = nullptr;
};

// Analizador de canales (seccion de la ventana principal): barre las bandas elegidas sin parar y recomienda canales para N pilotos
// analogicos y M HDZero (src/channel_advisor.h). Midiendo con el RTL8812BU no se ve video; con un ESP32-C5 si
// (src/survey_link.h).
class ChannelAnalyzer : public QWidget {
    Q_OBJECT
public:
    ChannelAnalyzer(Backend *backend, QWidget *parent = nullptr);
    void setAdapterOpen(bool open);  // el RTL8812BU; tambien llega solo, con el estado del backend
    // tambien puede medir con un ESP32-C5 (se elige con cual, src/receiver_picker.h); una llamada por placa
    void addEsp32c5(Backend *c5);
    // Movil: los ajustes, plegables. En vertical, encima de todo y a todo el ancho; en horizontal, debajo de la
    // recomendacion, en una columna a la izquierda del espectro, y la cabecera en una linea. Lo decide la ventana
    // (screenShape): dentro de su barra de desplazamiento, este no sabe cuanto sitio hay
    void setShape(ScreenShape s);
    // lo demas que esta en marcha, para elegir radio al empezar (SurveyLink::setRunning)
    void setRunningElsewhere(std::function<SurveyLink::Others()> f) { link_->setRunning(std::move(f)); }
    receivers::Receiver measuringOn() const { return isRunning() ? link_->receiver() : receivers::Receiver::None; }
    const Backend *measuringWith() const { return isRunning() ? link_->radio() : nullptr; }  // la radio (placa)
    // los nombres de las redes WiFi que ve la tarjeta del equipo, mientras se analiza (sin esto, solo su canal)
    void setWifiScanner(WifiScanner *s);
    bool isRunning() const { return session_.running(); }
    // el analizador de 2,4 GHz se ha puesto en marcha (el barrido ya es suyo): parar sin pedirselo al backend
    void abandon(const QString &why);
    void stop();  // si esta en marcha (tambien desde la seccion de video)
    // otros colores de estado (Ver > Colores para daltonicos, src/analyzer_style.h): leyenda, tablas y tarjeta
    void refreshColours();
    // Las pruebas manejan la ventana por sus controles (test/analyzer_driver.h). Esto no se ve en ellos: el reloj del
    // analisis (s; < 0: el real) y cuantas veces se ha recalculado la recomendacion (una por barrido, no por
    // actualizacion: test/analyzer_logic_test.cpp)
    void setTimeForTest(double s) { session_.setTimeForTest(s); }
    int recomputesForTest() const { return recomputes_; }

signals:
    void runningChanged(bool running);
    // empieza (o se arma: esperando a los pilotos) o acaba una carrera. La version web lo pasa a la pagina: el aviso
    // de version nueva espera, porque actualizar recarga la pagina y cortaria la carrera
    void racingChanged(bool racing);

protected:
    void changeEvent(QEvent *e) override;
    // cerrar la ventana del Historial lo devuelve a su pestana; la leyenda sigue a la grafica y se cierra con un clic
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    // ---- el constructor, por bloques de la ventana ----
    QLayout *buildHeader();
    QWidget *buildAnswer();
    QWidget *buildSide();
    void addBandsPanel(QVBoxLayout *side);
    void addPilotsPanel(QVBoxLayout *side);
    void narrowChanged(bool on);
    void regionChanged();
    QWidget *buildSpectrumLegend();
    QWidget *buildWaterfallLegend();
    void addSwatch(QGridLayout *lg, int row, int col, std::function<QPixmap()> draw, const char *name = nullptr);
    QWidget *buildAdvicePage();
    QWidget *buildRacePage();
    QWidget *buildHeat();  // la manga, en la cabecera
    void placeHeat(ScreenShape shape);
    void showHeatState();
    QString heatName() const;      // la manga elegida (con RotorHazard, la suya)
    void applyHeatCounts();        // cuantos pilotos: los de la manga; sin manga, los puestos a mano
    QStringList pinnedLabels() const;  // los fijados para la respuesta, con su piloto si vienen de una manga (HTML)
    void updatePinHint();
    // con manga y antes de la carrera: a que canal estaria mejor cada fijado malo ("R6" o "hdz:R6" -> "E5"),
    // compatibles entre si. Parada una carrera lo dice ella, con todo lo medido (nextRaceMoves)
    QMap<QString, QString> better_;
    QMap<QString, QString> betterChannels(const std::vector<advisor::Bin> &bins, const std::vector<advisor::Signal> &seen,
                                          const std::vector<advisor::Wifi> &wifi, const advisor::Advice &a) const;
    QHBoxLayout *buildRaceRow();
    void raceTableMenu(const QPoint &pos);
    void retranslate();
    void toggle();
    void updateStartButton();  // texto e icono: empezar o, en marcha, parar; y la radio con que mide
    void onStopped();     // el backend lo ha parado (otra orden): solo la ventana
    void showStopped(const QString &state, const QString &why);  // ya parado: boton, estado, carrera
    QByteArray airKey() const;        // los pilotos en el aire, sin la edad (cambia: hay que recomendar de nuevo)
    QStringList mineForView() const;  // mios para la grafica: marcados y en un canal fijado
    void updateAir();     // lista de pilotos en el aire
    // una fila de "En el aire": un piloto visto, uno mio que ya no se ve (o anadido a mano) o un fijado sin piloto
    struct AirRow {
        QString key;           // Pilot::airId; "pin:R3" / "pin:hdz:R3" el de un fijado sin piloto
        QString text;
        bool seen = false;     // en el ultimo envio de la radio
        bool pinned = false;   // en un canal fijado: cuenta como mio sin marcarlo
        QColor pinColour;      // el de su chincheta: el de su sistema, como en la grafica
        QString driftTip;      // desviado de su canal (src/channel_names.h): por que, o vacio
        QString stateTip;      // en el aire / no se ve desde hace... / anadido a mano
    };
    QVector<AirRow> airRows() const;
    void showAirRow(QListWidgetItem *it, const AirRow &r);
    void fillAddMenu(QMenu *menu);     // el menu de +: los canales, por bandas, y HDZero
    void addPilot(const QString &ch);  // "R3" o "hdz:R3": mio aunque no se vea
    void onSurvey(const SurveyData &d);
    // el boton Export...: lo medido (last_) en CSV, una fila por frecuencia, o la grafica en PNG, segun el nombre
    // (el escritorio: su dialogo de guardar elige el tipo)
    void exportSpectrum();
    QByteArray spectrumFile(bool png) const;  // lo que se guarda: el CSV de lo medido o la grafica en PNG
    static QString spectrumName();            // sin extension: "espectro-20261216-1830"
#ifdef Q_OS_WASM
    // el navegador no tiene dialogo de guardar con tipos: el boton despliega los dos y el elegido se guarda (webSave:
    // en Android se comparte, si no se descarga)
    void downloadSpectrum(bool png);
    QAction *exportCsvAct_ = nullptr, *exportPngAct_ = nullptr;
#endif
    // encendido con algo medido (last_); apagado, el tooltip dice por que
    void updateExportButton();
    // el boton Clear: un barrido limpio sin parar el analisis; en marcha y sin carrera (apagado, el tooltip dice por
    // que)
    void clearGraphs();
    void updateClearButton();
    void recompute();
    // ---- recompute(), por partes ----
    advisor::Advice pinnedOnlyAdvice() const;  // sin barridos: solo los fijados, sin medir
    QTreeWidgetItem *addPickRow(const advisor::Pick &p);  // fila de la tabla: casilla, sistema, canal, MHz
    // con manga, el titulo de cada grupo (los suyos, los recomendados) delante de su primera fila
    void addPickSection(const std::vector<advisor::Pick> &picks, size_t i);
    void showUnmeasured(const advisor::Advice &a);  // tabla y resumen sin barridos
    // fila de un canal recomendado; mineHere: mis pilotos que ya estan en el (race::already_on)
    void addAdviceRow(const advisor::Pick &p, const std::vector<advisor::Wifi> &wifi, const QStringList &mineHere);
    // la respuesta: que canales usar, en grande; debajo, los avisos; y el color de la tarjeta por el mas grave
    struct Answer {
        QString headline, details;
        Card::Tone tone = Card::Tone::Accent;
    };
    Answer answerFor(const advisor::Advice &a, const QStringList &toMove) const;
    void showAnswer(const Answer &a);
    // "149 (Casa)", "157-161": los canales de cada red, con su nombre si la tarjeta del equipo la ve
    QStringList wifiChannels(const std::vector<advisor::Wifi> &wifi, const QString &dash) const;
    QStringList saturationNotes(std::optional<double> rise) const;  // el receptor saturado (src/saturation.h)
    WifiScanner *wifiScan_ = nullptr;
    void logAdvice(const advisor::Advice &a, const QStringList &moving);  // al log, solo si cambia
    QString bands() const;
    // Candidatos de las bandas marcadas sin los canales quitados (excluded_): lo que se analiza y se recomienda
    std::vector<advisor::Candidate> analogCands() const;
    std::vector<advisor::Candidate> hdzCands() const;
    bool haveChannels() const;  // queda algun canal que analizar
    // canales de una banda: desplegable con una casilla por canal
    void showChannelMenu(int band, QToolButton *anchor);
    void setExcluded(const QStringList &names, bool excluded);  // y vuelve a barrer si cambia la zona
    void updateBandTexts();  // "R  Raceband (6/8)"
    void bandsChanged();     // guarda, rehace la zona a barrer y recalcula
    void range(double &lo, double &hi) const;
    QString noteText(const advisor::Pick &p, const std::vector<advisor::Wifi> &wifi) const;
    // los bins para el recomendador (mis pilotos quitados) y los pilotos ajenos; all: tambien los mios
    void prepare(std::vector<advisor::Bin> &bins, std::vector<advisor::Signal> &seen,
                 std::vector<advisor::Signal> *all = nullptr);
    advisor::Region region() const;
    void feedWifi();  // last_ -> wifiMem_

    // ---- canales fijados (ya repartidos a los pilotos: se guardan en "analyzer/pinned") y carrera ----
    struct Pin {
        QString name;  // "R3"
        bool hdzero = false;
        QString pilot;  // id de su piloto (src/heats.h) si viene de una manga; vacio: sin nombre
    };
    // "R3", "hdz:R3", "R3|<id del piloto>"; los que no existen se ignoran
    QVector<Pin> parsePins(const QStringList &s) const;
    std::vector<advisor::Candidate> pinnedCandidates() const;  // en el orden de pinned_ (= race_.health())
    bool isPinned(const QString &name, bool hdzero) const;
    QString pinsText() const;  // "R1, R3 HDZero"
    // cambio a mano (tabla, grafica, quitar todos) o al elegir una manga (heat: su id; a mano, ninguna): guarda,
    // reinicia el seguimiento si esta activo y recalcula
    void setPins(const QVector<Pin> &pins, const QString &heat = QString());
    void togglePin(const QString &name, bool hdzero);
    void savePins() const;
    bool pinnedMine(const Pilot &p) const;  // un piloto en un canal fijado cuenta como mio (no hace falta marcarlo)
    // ---- mangas guardadas (src/heats.h): elegir una fija sus canales con el nombre de cada piloto ----
    void reloadHeats();  // roster_ del .ini y el selector
    void chooseHeat(const QString &id);  // vacio: sin manga (los mismos fijados, sin nombres)
    void editHeats();  // la ventana de pilotos y mangas (src/heats_dialog.h), sin bloquear; aceptada, heatsEdited
    void heatsEdited(const heats::Roster &r, const QString &rotorHazard);  // se guarda (y su direccion) y se ve
    QString pinText(const Pin &p) const;  // "R3 · Ana", "R3 HDZero"; el nombre, el de ahora del piloto
    QString raceLabel(int i) const;  // el del fijado i de la carrera (race_.health()[i])
    heats::Roster roster_;
    QString heatId_;  // la manga elegida ("analyzer/heat"); vacio: fijados a mano
    // ---- RotorHazard (src/rotorhazard.h): con su direccion, una manga mas en el selector; elegida, se sigue la suya
    // (sus canales y pilotos, fuera de carrera) y su carrera empieza y para la de aqui. Solo en el escritorio ----
    void followRotorHazard(bool on);  // empezar o dejar de preguntarle
    void rotorHazardReplied(const rotorhazard::Reply &r);
    void rotorHazardLost(const QString &why);
    // su manga, en el selector (vacia: solo su nombre), y como va: el circulo, state (una palabra) y tip (mas)
    void showRotorHazard(const QString &heat, LinkState s, const QString &state, const QString &tip);
    QObject *rh_ = nullptr;  // la conexion (rotorhazard::Link); nullptr en la web
    std::optional<rotorhazard::Status> rhStatus_;  // lo ultimo que dijo, para empezar o parar al cambiar
    QString rhHeat_;  // el nombre de su manga; vacio en practica
    QLabel *heatLbl_ = nullptr;
    QComboBox *heat_ = nullptr;
    QToolButton *editHeats_ = nullptr;
    QWidget *heatBox_ = nullptr;    // los de arriba, juntos (placeHeat)
    QLabel *heatDot_ = nullptr, *heatState_ = nullptr;  // como va RotorHazard, al lado de la manga: circulo y palabra
    // why: por que empieza o para (para el historial); vacio = a mano con la casilla
    void setRace(bool on, const QString &why = QString());
    void updateRaceControls();
    void updateRace();  // panel de carrera
    // moves_: los cambios de canal para la carrera siguiente, al parar (y al Historial); en carrera, ninguno
    void nextRaceMoves();
    static QString moveText(const race::Move &m);  // "-> R5  (5806 MHz, +3 dB)"
    // fila i de la tabla de la carrera; worst: resaltada (el peor video). false: su recomendacion no es OK
    bool addRaceRow(int i, bool worst, const QFont &bold);
    QString raceAdviceText(bool allOk) const;  // bajo la tabla: los cambios a hacer, o que no hace falta ninguno
    void applyMoves(const std::vector<race::Move> &moves);  // fija los canales nuevos (Aplicar)
    // las de moves que siguen entre las recomendaciones de ahora (mismo piloto y canal nuevo) con la carrera en marcha:
    // un menu abierto mientras llegan barridos no aplica una ya pasada
    std::vector<race::Move> stillValid(const std::vector<race::Move> &moves) const;
    // texto de la columna Recomendacion de un canal en carrera (y su explicacion y color); noBetter: dice "sin canal
    // mejor" (noBetter_ para el siguiente barrido)
    void rowAdvice(int i, QString &rec, QString &tip, QColor &col, bool &noBetter) const;
    QVector<bool> noBetter_;  // por fila de la carrera: la ultima vez decia "sin canal mejor" (margen para quitarlo)
    void logRaceRow(int i, const QString &rec, const QString &tip, const QColor &col);  // al log y al Historial
    QString raceStateText() const;
    bool canApplyAlone(const race::Move &m) const;  // compatible con los fijados de ahora (sin las demas)
    // lo que esta en el aire para el seguimiento (visto hace menos de kRaceHoldS), con su SNR
    std::vector<advisor::Signal> raceSignals() const;
    void logIntruders() const;

    // ---- auto-inicio: armado, espera a que salgan armCount_ pilotos en sus canales fijados y empieza solo ----
    void setArmed(bool on);
    void checkArmed(const std::vector<advisor::Signal> &now);
    void checkLanded(const std::vector<advisor::Signal> &now);  // fin automatico: ya no queda ningun piloto
    race::AutoRun auto_;  // sin carrera, armada o en marcha, y cuando parar sola (src/race_monitor.h)
    bool racing_ = false;  // lo ultimo avisado con racingChanged
    QSpinBox *armCount_ = nullptr;  // 1..fijados; el maximo se muestra "todos"
    int armWanted_ = 0;             // los pilotos que se eligio esperar (0 = todos, aunque cambie el numero de fijados)
    int armWant() const;            // pilotos que hacen falta para empezar
    QLabel *armLbl_ = nullptr;
    // el boton de la carrera y su desplegable: empezar ya o al salir los pilotos (guardado), y parar sola
    void raceButtonClicked();
    QToolButton *raceMenuBtn_ = nullptr;
    QAction *startNow_ = nullptr, *startWhenUp_ = nullptr, *autoStop_ = nullptr;

    // ---- historial de la carrera (src/race_history.h): avisos, recomendaciones, cambios y el resumen final ----
    using Ev = RaceHistory::Ev;
    void addEvent(Ev kind, const QString &channel, const QString &what, const QString &detail = QString(),
                  int pilot = -1, const QString &stats = QString(),
                  const QString &to = QString());  // con el barrido de race_; to: Move, a que canal
    void addSummary();      // al parar: como ha ido cada canal
    void beginRaceRec();    // empieza el seguimiento (o vuelve a empezar con otros fijados)
    // acaba la carrera en el Historial y apunta a cada piloto con nombre en su historial (src/pilot_log.h)
    void endRaceRec();
    QString raceHeat_;      // la manga de la carrera en marcha, como se llamaba al empezar (vacio: sin manga)
    void updateHistoryTab(int events);  // el titulo de la pestana
    RaceHistory *history_ = nullptr;
    // el Historial puede ir en una ventana suya (mas sitio para las imagenes): en la pestana, su sitio (historyHost_)
    // o un aviso con un boton para traerlo de vuelta
    QWidget *buildHistoryPage();
    void setHistoryInWindow(bool on);
    bool historyShown() const;  // a la vista: su pestana elegida o su ventana abierta
    QString historyTitle() const;  // el de su ventana
    QStackedWidget *historyPage_ = nullptr;
    // la pestana de la carrera: en vivo o su historial, como digan sus botones, en la esquina de las pestanas
    QStackedWidget *raceViews_ = nullptr;
    QToolButton *liveBtn_ = nullptr, *historyBtn_ = nullptr;
    QWidget *buildRaceSwitch();
    QWidget *historyHost_ = nullptr, *historyWin_ = nullptr;
    QLabel *historyElsewhere_ = nullptr;
    QPushButton *historyBack_ = nullptr;
    // ---- prueba visual (src/race_evidence.h): la imagen del peor momento de cada empeoramiento, al Historial ----
    race::Evidence evidence_;
    QVector<PilotShot> pendingShots_;  // las llegadas desde el ultimo barrido de la carrera, la ultima de cada piloto
    void keepShots(const QVector<PilotShot> &shots);  // a pendingShots_
    void updateShots();  // requestShots: los analogicos fijados de la carrera en marcha (ninguno parada)
    void feedEvidence();  // un barrido de la carrera: a cada fijado analogico, su imagen (si llego) y como se ha visto

    QVector<Pin> pinned_;
    race::Monitor race_;
    std::vector<race::Move> moves_;  // los cambios para la carrera siguiente (columna Recomendacion, boton Apply)
    // lo ultimo escrito en el log (recomendacion y estado de cada canal en carrera): solo se escribe al cambiar
    QString adviceLogKey_;
    QStringList raceLogKeys_;
    QTabWidget *tabs_ = nullptr;
    QLabel *pinHint_ = nullptr;
    QPushButton *unpinBtn_ = nullptr;
    ActionButton *raceBtn_ = nullptr;
    QLabel *raceState_ = nullptr, *raceAdvice_ = nullptr;
    QPushButton *applyBtn_ = nullptr;
    QTreeWidget *raceTable_ = nullptr;

    QVector<QCheckBox *> bandBoxes_;
    QVector<QToolButton *> bandBtns_;
    QStringList excluded_;  // canales de las bandas marcadas que no se analizan ("R2"; "analyzer/excluded")
    QSpinBox *nAnalog_ = nullptr, *nHdz_ = nullptr;
    QCheckBox *narrow_ = nullptr;
    QComboBox *memory_ = nullptr;
    QComboBox *region_ = nullptr;  // reglas WiFi (UE / EE. UU.): hasta donde llega el bloque de cada canal
    QLabel *regionLbl_ = nullptr;
    advisor::WifiMemory wifiMem_;  // redes WiFi vistas en este analisis (un AP callado se ve a ratos)
    SurveySession session_;        // en marcha, adaptador, paradas pendientes y el reloj del analisis
    SurveyLink *link_ = nullptr;   // el barrido, con la radio que toca
    ReceiverPicker *receiver_ = nullptr;
    void updateOpen();             // si se puede medir (o seguir midiendo): de link_
    QString connectFirst() const;  // el aviso de que falta la radio
    double surveyT_ = 0;           // s de session_.now() en el ultimo barrido recibido
    QLabel *memoryLbl_ = nullptr;
    QListWidget *air_ = nullptr;  // pilotos en el aire; marcados = mios (su canal no cuenta como ocupado)
    QToolButton *addPilotBtn_ = nullptr;  // + : anadir uno mio sin verlo (solo analizando: al empezar se olvidan)
    QHash<QString, double> seenT_;        // por Pilot::airId, surveyT_ de la ultima vez que se vio
    QLabel *airTitle_ = nullptr;
    AirIds airIds_;
    QStringList mine_;            // Pilot::airId de los marcados como mios
    // Mis pilotos (marcados o en un canal fijado) la ultima vez que se listaron: sin video la radio deja de listarlos
    // a los pocos barridos, pero siguen emitiendo, y prepare() quita su senal hasta kOnAirS (rememberOwn)
    struct OwnSeen {
        Pilot p;           // como se listo
        double t = 0;      // surveyT_ de entonces
        float peak = 0;    // la SNR mas alta del ultimo kOnAirS (sus bandas laterales llegan mas lejos)
        double peakT = 0;  // cuando se midio
    };
    QHash<QString, OwnSeen> ownSeen_;  // por Pilot::airId
    void rememberOwn();
    QVector<int> seenIdx_;        // Signal pasada al recomendador -> indice en last_.pilots
    ActionButton *startBtn_ = nullptr;
    QString startKey_;  // la tecla de startBtn_ (kStartStopKey), escrita para su ayuda
    QLabel *bandsTitle_ = nullptr, *pilotsTitle_ = nullptr, *analogLbl_ = nullptr, *hdzLbl_ = nullptr;
    QLabel *title_ = nullptr, *hint_ = nullptr, *state_ = nullptr;
    Card *answerCard_ = nullptr;
    QLabel *headline_ = nullptr, *summary_ = nullptr;
    QVector<QLabel *> legendText_;
    std::vector<std::pair<QLabel *, std::function<QPixmap()>>> swatches_;  // las muestras de la leyenda y su dibujo
    void redrawSwatches();
    void retranslateLegend();
    void placeAnswer(bool left);         // la recomendacion, encima del espectro o a su izquierda (setShape)
    void placeHeader(ScreenShape shape);  // la etiqueta de carrera y el estado, en su linea (setShape)
    void retitleGraphs();  // los titulos del espectro y la cascada (cortos en un movil: setShape)
    // las leyendas: una por grafica, encima de ella al abrirla con su boton
    struct Legend {
        QToolButton *button = nullptr;  // en la linea de encima de la grafica
        QFrame *box = nullptr;
        QWidget *graph = nullptr;
    };
    static constexpr size_t kSpectrumLegend = 0, kWaterfallLegend = 1;
    std::array<Legend, 2> legends_;
    QToolButton *legendButton(size_t i, const char *name);
    void legendBox(size_t i, const char *name, QWidget *content, QWidget *graph);
    void showLegend(size_t i, bool on);
    void placeLegend(const Legend &l);
    void tintIcons();  // los iconos de los botones de encima de las graficas y el fondo de las leyendas
    QLabel *spectrumTitle_ = nullptr;
    QToolButton *holdBtn_ = nullptr;  // retencion de picos (SpectrumView::setPeakHold)
    QToolButton *exportBtn_ = nullptr;  // exportar el espectro (exportSpectrum)
    bool compact_ = false;              // setShape: en un movil
    QToolButton *clearBtn_ = nullptr;   // limpiar las graficas (clearGraphs)
    QLabel *raceNotice_ = nullptr;      // "carrera en curso", junto al titulo (updateRaceControls)
    // las dos lineas de la cabecera: titulo y botones; estado. raceNotice_ va en una u otra, y en un movil en
    // horizontal todo va en la primera, sin titulo (setShape)
    QHBoxLayout *headRow_ = nullptr, *stateRow_ = nullptr;
    SpectrumView *view_ = nullptr;
    WaterfallView *waterfall_ = nullptr;  // bajo la grafica, una fila por pasada (src/waterfall_view.h)
    Collapsible *waterfallBox_ = nullptr;
    QBoxLayout *body_ = nullptr;  // leftColumn_ y mainColumn_: lado a lado o, en un movil en vertical, uno encima
    // a la izquierda, los ajustes y, en un movil en horizontal, encima de ellos la recomendacion (answerCard_)
    QWidget *leftColumn_ = nullptr;
    QVBoxLayout *mainColumn_ = nullptr;  // la recomendacion (salvo en horizontal), las graficas y las pestanas
    QWidget *side_ = nullptr;     // los ajustes (buildSide)
    Collapsible *settings_ = nullptr;  // side_, plegable en compacto (en un movil); a lo ancho, siempre abierto
    QTreeWidget *table_ = nullptr;
    SurveyData last_;
    saturation::FloorWatch floor_;  // el suelo de este analisis (src/saturation.h)
    // por barrido, no por actualizacion: el backend manda el espectro cada segundo y un barrido tarda ~3 s. El
    // seguimiento de carrera, la memoria WiFi y la recomendacion solo avanzan con un barrido nuevo (o, la
    // recomendacion, si cambian los pilotos en el aire); en medio solo se repinta la grafica
    int lastSweep_ = -1;
    // session_.now() del ultimo barrido pasado al seguimiento de carrera (raceSignals: que se midio desde entonces)
    double raceFedT_ = -1;
    QByteArray airKey_;           // los pilotos en el aire (sin la edad) del ultimo recompute
    advisor::Advice advice_;      // la ultima recomendacion (para repintar la grafica entre barridos)
    int recomputes_ = 0;
};
