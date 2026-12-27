#pragma once
#include <QElapsedTimer>
#include <QFontMetrics>
#include <QHash>
#include <QMap>
#include <QVector>
#include <QWidget>

#include <algorithm>
#include <optional>

#include "analyzer_style.h"  // SpanMeter
#include "backend.h"
#include "channel_advisor.h"

class QTimer;
class WifiScanner;

// Grafica del analizador: espectro medio, picos y la ultima pasada ("ahora"), en dB sobre el suelo; zonas
// con rafagas, los canales candidatos coloreados por interferencia, lo que ya hay en el aire y los canales
// recomendados (los fijados, distintos).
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
    // y con una referencia (ref: su media ahi), otra linea: "reference 3 dB (+9)"
    static QStringList cursorText(double mhz, const QVector<SpectrumPoint> &cells, std::optional<float> held = {},
                                  std::optional<float> ref = {});
    // retencion de picos (boton Max hold): lo mas alto visto en cada MHz, aunque ya no este. Al encenderla y al
    // empezar otro analisis, desde lo de ahora
    void setPeakHold(bool on);
    // comparar (boton Compare): al encenderlo, la media de ahora queda como referencia, y se marca lo que cambia desde
    // entonces. Se conserva al limpiar y al empezar otro analisis: es para ver el antes y el despues
    void setCompare(bool on);
    enum class Change { None, New, Gone };
    static constexpr float kChangeDb = 3;  // menos que esto, la media se mueve sola
    static Change changeOf(float meanDb, float refDb);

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
    void drawNow(QPainter &p, const Geometry &g) const;        // la ultima pasada sola
    void drawReference(QPainter &p, const Geometry &g) const;  // la referencia y lo que ha cambiado
    void drawHold(QPainter &p, const Geometry &g) const;       // la retencion de picos
    void drawCells(QPainter &p, const Geometry &g, const QMap<int, float> &cells, const QColor &c) const;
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
    QMap<int, float> reference_;  // comparar: por MHz, la media de cuando se encendio (vacia: apagado)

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
