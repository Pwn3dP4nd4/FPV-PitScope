#pragma once
#include <QWidget>

#include <algorithm>
#include <optional>
#include <vector>

#include "channel_advisor.h"
#include "waterfall.h"

// Cascada bajo la grafica del analizador de 5,8 GHz: las pasadas del barrido (waterfall::History), la mas reciente
// arriba, cada una con el alto del tiempo que duro (kMsPerPx por pixel; las que quepan), el pico
// de cada pasada en color (del suelo, apenas tenido, a rojo: un WiFi a rafagas se ve aunque su media no suba) y
// el mismo eje de MHz que la grafica (SpectrumView::plotLeft).
// Los canales fijados, con sus bordes. Con el raton encima, la frecuencia, el canal, el nivel y hace cuanto.
class WaterfallView : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallView(QWidget *parent = nullptr);
    // el tiempo de cada pixel de alto: el barrido mas rapido de toda la banda (~1,5 s) ocupa uno
    static constexpr int kMsPerPx = 1500;
    QSize sizeHint() const override { return {760, 150}; }
    void clear();  // al empezar un analisis: lo de antes se olvida
    // una actualizacion del espectro (Backend::surveyUpdated) a la hora nowMs
    void add(const SurveyData &d, qint64 nowMs);
    // la zona que se ve y los canales fijados (de la recomendacion)
    void setAxis(double loMHz, double hiMHz, const advisor::Advice &a);
    // el texto con el raton en mhz a px pixeles de arriba (kMsPerPx cada uno): "5806 MHz · R5" y
    // "peak 12 dB · 30 s ago"
    QStringList cursorText(double mhz, int px) const;
    const waterfall::History &history() const { return hist_; }
    // el color de un pico de db dB sobre el suelo (base: el fondo); tambien la muestra de la leyenda
    static QColor levelColour(float db, const QColor &base);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    struct Geometry {  // x por MHz como la grafica; y por tiempo (kMsPerPx por pixel)
        int left = 0, right = 0, top = 0, bottom = 0;
        double lo = 0, hi = 1;
        double x(double mhz) const { return left + (mhz - lo) / (hi - lo) * (right - left); }
        int slices() const { return std::min(int(waterfall::kKeepMs / kMsPerPx), bottom - top); }
    };
    Geometry geometry() const;
    void drawRows(QPainter &p, const Geometry &g) const;
    void drawTimeAxis(QPainter &p, const Geometry &g) const;  // hace cuanto, cada minuto
    void drawPins(QPainter &p, const Geometry &g) const;
    void drawCursor(QPainter &p, const Geometry &g) const;

    struct Pin {
        double lo, hi;
        bool hdzero;
    };
    waterfall::History hist_;
    double lo_ = 5640, hi_ = 5950;
    std::vector<Pin> pins_;
    qint64 nowMs_ = 0;
    std::optional<QPointF> mouse_;
};
