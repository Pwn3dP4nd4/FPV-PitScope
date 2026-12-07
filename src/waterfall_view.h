#pragma once
#include <QWidget>

#include <optional>
#include <vector>

#include "channel_advisor.h"
#include "waterfall.h"

// Cascada bajo la grafica del analizador de 5,8 GHz: una fila por pasada del barrido (waterfall::History), la mas
// reciente arriba, el nivel en color (de nada a rojo) y el mismo eje de MHz que la grafica (SpectrumView::plotLeft).
// Los canales fijados, con sus bordes. Con el raton encima, la frecuencia, el canal, el nivel y hace cuanto.
class WaterfallView : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallView(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {760, 130}; }
    void clear();  // al empezar un analisis: lo de antes se olvida
    // una actualizacion del espectro (Backend::surveyUpdated) a la hora nowMs
    void add(const SurveyData &d, qint64 nowMs);
    // la zona que se ve y los canales fijados (de la recomendacion)
    void setAxis(double loMHz, double hiMHz, const advisor::Advice &a);
    // el texto con el raton en mhz sobre la fila row (0 = la mas reciente): "5806 MHz · R5" y "12 dB · 30 s ago"
    QStringList cursorText(double mhz, int row) const;
    const waterfall::History &history() const { return hist_; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    struct Geometry {  // x por MHz como la grafica; y por fila (kRows filas en toda la altura)
        int left = 0, right = 0, top = 0, bottom = 0;
        double lo = 0, hi = 1;
        double x(double mhz) const { return left + (mhz - lo) / (hi - lo) * (right - left); }
        double rowH() const { return double(bottom - top) / waterfall::kRows; }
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
