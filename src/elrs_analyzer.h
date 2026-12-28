#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QFontMetrics>
#include <QMap>
#include <QPixmap>
#include <QVector>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "analyzer_style.h"  // SpanMeter
#include "backend.h"
#include "elrs_advisor.h"
#include "screen_shape.h"
#include "survey_link.h"
#include "survey_session.h"

class Card;
class ActionButton;
class Collapsible;
class ReceiverPicker;
class QCheckBox;
class QComboBox;
class QBoxLayout;
class QGridLayout;
class QHBoxLayout;
class QLayout;
class QLabel;
class QPushButton;
class QSpinBox;
class QTextBrowser;
class QTimer;
class QTreeWidget;

// Grafica del analizador de 2,4 GHz: espectro medio y picos (dB sobre el suelo), los canales WiFi detectados (sus
// 16.6 MHz) y, debajo, los 80 canales de ELRS coloreados por lo ocupados que estan. Arriba, la barra de barrido: cada MHz
// se ilumina al volver a medirse (SpectrumPoint::seq) y se va apagando; donde va el barrido, una franja tenue. Con el
// raton encima, su frecuencia; con dos clics (o arrastrando), cuantos MHz hay entre los dos puntos (SpanMeter).
class WifiScanner;

class ElrsView : public QWidget {
    Q_OBJECT
public:
    explicit ElrsView(QWidget *parent = nullptr);
    void setData(const QVector<SpectrumPoint> &bins, const elrs::Report &r);
    // analisis en marcha: la barra de barrido se anima; al empezar, lo de antes se olvida
    void setScanning(bool on);
    void setWifiNames(const WifiScanner *s) { wifiNames_ = s; }  // los nombres de las redes WiFi (o ninguno)
    QSize sizeHint() const override { return {760, 300}; }
    static constexpr double kLo = 2398, kHi = 2484;
    static constexpr int kFadeMs = 900;  // lo que tarda un MHz recien medido en apagarse en la barra
    // la etiqueta del cursor en mhz: "2440 MHz · ELRS 41" (su canal, 1..80, si cae en uno) y, si hay un bin
    // medido a menos de medio MHz, "avg 6 dB · peak 11 dB"
    static QStringList cursorText(double mhz, const QVector<SpectrumPoint> &bins);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    std::optional<double> mhzAt(double x) const;  // los MHz en x, si cae en el eje de frecuencias
    // ---- paintEvent(), por capas ----
    struct Geometry {  // ejes del pintado: x por MHz (kLo..kHi), y por dB (0..dbMax); fila de WiFi arriba, ELRS abajo
        QFontMetrics fm;
        int left = 0, right = 0, wifiRowH = 0, elrsRowH = 0, barTop = 0, barH = 0, top = 0, plotBottom = 0;
        double dbMax = 40;
        double x(double mhz) const { return left + (mhz - kLo) / (kHi - kLo) * (right - left); }
        double mhz(double px) const { return kLo + (px - left) / (right - left) * (kHi - kLo); }
        double y(double db) const { return plotBottom - std::clamp(db, 0.0, dbMax) / dbMax * (plotBottom - top); }
    };
    void drawGrid(QPainter &p, const Geometry &g) const;
    void drawSweepBar(QPainter &p, const Geometry &g) const;     // que parte se acaba de medir
    void drawUnreachable(QPainter &p, const Geometry &g) const;  // lo que el adaptador no alcanza
    void drawWifi(QPainter &p, const Geometry &g) const;
    void drawSpectrum(QPainter &p, const Geometry &g) const;
    void drawAxis(QPainter &p, const Geometry &g) const;
    void drawChannels(QPainter &p, const Geometry &g) const;     // los 80 canales de ELRS
    void drawCursor(QPainter &p, const Geometry &g) const;       // la frecuencia bajo el raton
    void drawSpan(QPainter &p, const Geometry &g) const;         // el medidor de ancho
    QVector<SpectrumPoint> bins_;
    elrs::Report report_;
    const WifiScanner *wifiNames_ = nullptr;
    QHash<int, quint32> cellSeq_;  // por MHz: el ultimo seq visto
    QHash<int, qint64> cellT_;     // y cuando cambio (ms de clock_)
    QElapsedTimer clock_;
    QTimer *anim_ = nullptr;
    bool scanning_ = false;
    std::optional<double> mouseX_;  // el raton, si esta sobre la grafica
    SpanMeter meter_;
    double left_ = 0, right_ = 1;   // el eje x del ultimo pintado (raton -> MHz)
};

// Analizador de 2,4 GHz (seccion de la ventana principal): barre 2402-2482 MHz sin parar y dice que canales de ELRS estan ocupados, que
// redes WiFi y otras emisiones hay, y como configurar ELRS para aguantarlo (src/elrs_advisor.h). Mide con el
// RTL8812BU (receivers::canDo): sin video mientras tanto, y si el de 5,8 GHz tambien lo usa, uno de los dos para.
class ElrsAnalyzer : public QWidget {
    Q_OBJECT
public:
    ElrsAnalyzer(Backend *backend, QWidget *parent = nullptr);
    bool isRunning() const { return session_.running(); }
    void setAdapterOpen(bool open);  // el RTL8812BU; tambien llega solo, con el estado del backend
    // una llamada por placa C5: se ve con que radio mide (src/receiver_picker.h); el C5 aun no hace este (canDo)
    void addEsp32c5(Backend *c5);
    // lo demas que esta en marcha, para elegir radio al empezar (SurveyLink::setRunning)
    void setRunningElsewhere(std::function<SurveyLink::Others()> f) { link_->setRunning(std::move(f)); }
    receivers::Receiver measuringOn() const { return isRunning() ? link_->receiver() : receivers::Receiver::None; }
    const Backend *measuringWith() const { return isRunning() ? link_->radio() : nullptr; }  // la radio (placa)
    // los nombres de las redes WiFi que ve la tarjeta del equipo, mientras se analiza (sin esto, solo su canal)
    void setWifiScanner(WifiScanner *s);
    // el otro analizador se ha puesto en marcha (el barrido ya es suyo): parar sin pedirselo al backend
    void abandon(const QString &why);
    void stop();  // si esta en marcha (tambien desde la seccion de video)
    // como se coloca segun la pantalla: en un movil, los ajustes plegados y todo a lo ancho de la pagina
    void setShape(ScreenShape shape);
    // otros colores de estado (Ver > Colores para daltonicos, src/analyzer_style.h): la leyenda y la grafica
    void refreshColours();
    // el reloj del analisis (s; < 0: el real); lo demas, por sus controles (test/analyzer_driver.h)
    void setTimeForTest(double s) { session_.setTimeForTest(s); }

signals:
    void runningChanged(bool running);
    void connectAdapterAsked();  // con solo el C5: el boton de la tarjeta del resultado

protected:
    void changeEvent(QEvent *e) override;

private:
    // ---- el constructor, por bloques de la ventana ----
    // ---- de mas a menos importante: titulo y Empezar, ajustes, veredicto, Lua y en el aire, grafica y el porque
    QLayout *buildHeader();
    QWidget *buildControls();
    QWidget *buildVerdict();
    QLayout *buildResults();
    QWidget *buildWhy();
    Collapsible *buildLegendBlock();
    struct Swatch {
        std::function<QPixmap()> draw;
        QString name;  // objectName, para las pruebas (vacio: sin el)
    };
    void addSwatches(const QVector<Swatch> &swatches);
    void redrawSwatches();
    void placeLegend(bool narrow);        // en dos filas o, en un movil en vertical, en dos columnas
    void placeHeader(ScreenShape shape);  // el estado y "parar solo"
    void fitAir();                        // el alto de "En el aire"
    void connectSettings();
    void retranslate();
    void toggle();
    void updateStartButton();  // texto e icono: empezar o, en marcha, parar
    void onSurvey(const SurveyData &d);
    void onStopped();
    void recompute();
    void updateVerdict();  // el veredicto, en grande, y su resumen (o que hacer, si no lo hay)
    void updateLua();
    void updateDetected();
    void holdReport(double t);
    void setDetectedRows(const QStringList &keys, double t);
    void showDetectedTexts(const QStringList &keys, double t);
    void updateTips();
    QString tipText(elrs::Tip t) const;
    QString rateAdvice(elrs::Verdict v) const;
    QString modeTable() const;  // perdida estimada de los modos del uso elegido
    QString luaTable(const elrs::LuaSetup &s) const;  // que poner en el script Lua, en el orden de su menu
    QString verdictText() const;
    void showStopped(const QString &state);  // ya parado: boton y estado
    // El veredicto que se muestra: cambia solo si el nuevo dura kHoldS (no salta a cada barrido). immediate: ya
    // (al cambiar un ajuste, o el primero)
    void settleVerdict(bool immediate);
    void buildLegend();
    void checkSteady();  // parar solo (autoStop_) cuando lo que se ve lleva kSteadyS sin cambiar
    void noteChange(const QString &from, const QString &to, double t);  // claves de updateTips
    void stopIfDone(double t);
    elrs::Use use() const;
    elrs::Region region() const;

    QComboBox *use_ = nullptr, *region_ = nullptr, *memory_ = nullptr;
    QSpinBox *pilots_ = nullptr;  // otros pilotos con ELRS de 2,4 GHz a la vez
    QLabel *useLbl_ = nullptr, *regionLbl_ = nullptr, *memoryLbl_ = nullptr, *pilotsLbl_ = nullptr;
    ActionButton *startBtn_ = nullptr;
    QString startKey_;  // la tecla de startBtn_ (kStartStopKey), escrita para su ayuda
    QBoxLayout *head_ = nullptr, *headRow_ = nullptr;  // la cabecera y su primera linea
    Collapsible *settings_ = nullptr;                  // los ajustes, plegables en un movil
    QBoxLayout *settingsBox_ = nullptr;
    std::vector<QBoxLayout *> settingRows_;            // sus dos filas: en vertical, un ajuste por linea
    QBoxLayout *results_ = nullptr;                    // el Lua y lo que hay en el aire
    QCheckBox *autoStop_ = nullptr;  // parar solo cuando el resultado ya no cambia
    QLabel *title_ = nullptr, *state_ = nullptr, *detectedTitle_ = nullptr;
    QPushButton *connectAdapter_ = nullptr;  // solo con el C5 y sin el adaptador (updateVerdict)
    Card *verdictCard_ = nullptr, *luaCard_ = nullptr, *air_ = nullptr;
    QLabel *verdict_ = nullptr, *summary_ = nullptr, *luaTitle_ = nullptr, *lua_ = nullptr;
    Collapsible *why_ = nullptr;  // "Por que y mas consejos": tips_, plegado la primera vez
    // leyenda: muestras de color con su texto (dos filas) y una nota debajo
    QVector<QLabel *> legendText_;
    std::vector<std::pair<QLabel *, std::function<QPixmap()>>> swatches_;  // las muestras de la leyenda y su dibujo
    QGridLayout *legendGrid_ = nullptr;
    Collapsible *legend_ = nullptr;  // la leyenda y su nota, plegables (src/collapsible.h)
    bool portrait_ = false;  // un movil en vertical (setShape)
    QLabel *legendGraph_ = nullptr, *legendElrs_ = nullptr, *legendNote_ = nullptr;
    ElrsView *view_ = nullptr;
    WifiScanner *wifiScan_ = nullptr;
    QString wifiTitle(const elrs::Wifi &w) const;  // "WiFi channel 6 (Casa)"
    QTreeWidget *detected_ = nullptr;
    QTextBrowser *tips_ = nullptr;
    SurveySession session_;  // en marcha, adaptador, paradas pendientes y el reloj del analisis
    SurveyLink *link_ = nullptr;  // el barrido, con la radio que toca
    ReceiverPicker *receiver_ = nullptr;
    void updateOpen();            // si se puede medir (o seguir midiendo): de link_
    // ---- lo que se muestra no salta a cada barrido ----
    static constexpr double kHoldS = 8;      // un veredicto nuevo tiene que durar esto para mostrarse
    static constexpr double kKeepS = 12;     // una sugerencia o algo "en el aire" sigue a la vista esto tras dejar de verse
    static constexpr double kRenderS = 5;    // las sugerencias (sus cifras) se rehacen como mucho cada esto
    static constexpr double kDimS = 5;       // una fila de "En el aire" sin verse esto: mas tenue
    static constexpr double kMinRunS = 30;   // parar solo: al menos esto midiendo (un AP callado se pilla a ratos)
                                             // y mas que la media mas larga (20 s): al parar, esta llena
    static constexpr double kSteadyS = 15;   // y el veredicto y las sugerencias no han cambiado en esto
    static constexpr double kMaxRunS = 120;  // y, cambie o no, como mucho esto
    struct Held {                            // una fila de "En el aire"
        QStringList cols;
        QColor colour;
        double seen = 0;
    };
    // Lo de un analisis: al empezar otro se vuelve a los valores de aqui (run_ = Run{}), sin olvidar ninguno
    struct Run {
        SurveyData last;
        elrs::Report report;
        elrs::Report shownReport;            // el informe de las cifras del resumen y la tira (= veredicto mostrado)
        int shownSweep = -1;                 // el barrido de shownReport
        QString lastChange;                  // lo ultimo que cambio (para decirlo al parar a los kMaxRunS)
        QString currentTipsKey;              // la estructura de las sugerencias de ahora (updateTips)
        QString steadyKey;                   // lo que se ve (veredicto, sugerencias, en el aire) y desde cuando
        double steadySince = 0;
        elrs::Verdict shownVerdict = elrs::Verdict::Unknown, candVerdict = elrs::Verdict::Unknown;
        double candSince = 0;
        QHash<int, double> tipSeen;          // por sugerencia: la ultima vez que salio
        QMap<QString, Held> held;            // por clave ("wifi:06", "other:1:2450"): ordenadas
        QStringList shownKeys;
        QString tipsKey, tipsHtml;           // lo ultimo dibujado en las sugerencias (y su estructura)
        double tipsT = -1e9;
        int sweeps = 0;
    };
    Run run_;
};
