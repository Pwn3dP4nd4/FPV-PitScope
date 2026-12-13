#include "waterfall_view.h"

#include <QImage>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>

#include "analyzer_style.h"
#include "channel_analyzer.h"  // SpectrumView::plotLeft
#include "channel_names.h"

namespace {
// del pico de la pasada (dB sobre el suelo) al color: el suelo (su pico, ~3 dB: survey_test) apenas tenido, para que
// se vea que se mide; azul con algo, amarillo y rojo con un VTX cerca o una rafaga de WiFi (los colores de la grafica:
// el barrido, aviso y ocupado)
QColor mix(const QColor &a, const QColor &b, float t) {
    return QColor::fromRgbF(a.redF() + t * (b.redF() - a.redF()), a.greenF() + t * (b.greenF() - a.greenF()),
                            a.blueF() + t * (b.blueF() - a.blueF()));
}
}  // namespace

QColor WaterfallView::levelColour(float db, const QColor &base) {
    struct Stop {
        float db;
        QColor c;
    };
    const Stop stops[] = {{1, base}, {4, mix(base, kSweepColour, 0.2f)}, {9, kSweepColour}, {16, warnColour()},
                          {25, badColour()}};
    if (db <= stops[0].db) return base;
    for (size_t i = 1; i < std::size(stops); i++) {
        if (db > stops[i].db) continue;
        return mix(stops[i - 1].c, stops[i].c, (db - stops[i - 1].db) / (stops[i].db - stops[i - 1].db));
    }
    return stops[std::size(stops) - 1].c;
}

WaterfallView::WaterfallView(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("waterfall"));
    setMinimumHeight(120);  // ~58 pasadas: unos 3 min con el barrido de toda la banda
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setMouseTracking(true);
}

void WaterfallView::clear() {
    hist_.clear();
    update();
}

void WaterfallView::add(const SurveyData &d, qint64 nowMs) {
    hist_.add(d.bins, d.sweeps, nowMs);
    nowMs_ = nowMs;
    update();
}

void WaterfallView::setAxis(double lo, double hi, const advisor::Advice &a) {
    lo_ = lo;
    hi_ = hi;
    pins_.clear();
    for (const auto &pk : a.picks)
        if (pk.pinned) {
            const double half = advisor::width(pk.r.ch) / 2;
            pins_.push_back({pk.r.ch.mhz - half, pk.r.ch.mhz + half, pk.r.ch.hdzero});
        }
    update();
}

WaterfallView::Geometry WaterfallView::geometry() const {
    Geometry g;
    g.left = SpectrumView::plotLeft(QFontMetrics(font()));
    g.right = width() - SpectrumView::kPlotRightMargin;
    g.top = 2;
    g.bottom = height() - 2;
    g.lo = lo_;
    g.hi = hi_;
    return g;
}

void WaterfallView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    const Geometry g = geometry();
    if (g.right <= g.left) return;
    drawRows(p, g);
    drawTimeAxis(p, g);
    drawPins(p, g);
    drawCursor(p, g);
}

// una imagen de un pixel por MHz y fila, estirada sin suavizar: cada pasada se ve como una franja
void WaterfallView::drawRows(QPainter &p, const Geometry &g) const {
    const int first = int(std::floor(lo_)), cells = int(std::ceil(hi_)) - first;
    if (cells <= 0) return;
    const int shown = g.rows();
    if (shown <= 0) return;
    QImage img(cells, shown, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    const QColor base = palette().color(QPalette::Base);
    const auto &rows = hist_.rows();
    for (size_t r = 0; r < rows.size() && int(r) < shown; r++)
        for (const auto &[mhz, db] : rows[r].db)
            if (mhz >= first && mhz < first + cells) img.setPixelColor(mhz - first, int(r), levelColour(db, base));
    // en alto, un numero entero de pixeles por fila: ninguna se pierde al estirar
    p.drawImage(QRectF(g.x(first), g.top, g.x(first + cells) - g.x(first), shown * kRowPx), img);
    QColor frame = palette().color(QPalette::Text);
    frame.setAlpha(70);
    p.setPen(frame);
    p.drawRect(QRectF(g.left, g.top, g.right - g.left, g.bottom - g.top));
}

// a la izquierda, en el margen de los dB de la grafica: "1 min", "2 min"... donde empieza cada minuto atras
void WaterfallView::drawTimeAxis(QPainter &p, const Geometry &g) const {
    const QFontMetrics fm(font());
    p.setPen(palette().color(QPalette::Text));
    const auto &rows = hist_.rows();
    qint64 shown = 0;
    for (size_t r = 0; r < rows.size() && int(r) < g.rows(); r++) {
        const qint64 min = (nowMs_ - rows[r].tMs) / 60000;
        if (min <= shown) continue;
        shown = min;
        const double y = g.top + (double(r) + 0.5) * kRowPx;
        if (y + fm.height() / 2.0 > g.bottom) break;
        p.drawText(QRectF(0, y - fm.height() / 2.0, g.left - 4, fm.height()), Qt::AlignRight | Qt::AlignVCenter,
                   tr("%1 min").arg(min));
    }
}

void WaterfallView::drawPins(QPainter &p, const Geometry &g) const {
    for (const Pin &pin : pins_) {
        p.setPen(QPen(withAlpha(pin.hdzero ? kHdzColour : kAnalogColour, 200), 1, Qt::DashLine));
        for (double f : {pin.lo, pin.hi})
            if (f >= lo_ && f <= hi_) p.drawLine(QPointF(g.x(f), g.top), QPointF(g.x(f), g.bottom));
    }
}

QStringList WaterfallView::cursorText(double mhz, int row) const {
    QStringList t = freqCursorText(mhz, chnames::resolve(mhz).label(), {});
    const auto &rows = hist_.rows();
    if (row < 0 || row >= int(rows.size())) return t;
    const qint64 ago = (nowMs_ - rows[size_t(row)].tMs) / 1000;
    const auto it = rows[size_t(row)].db.find(int(std::floor(mhz)));
    t << (it == rows[size_t(row)].db.end() ? tr("%1 s ago").arg(ago)
                                           : tr("peak %1 dB · %2 s ago").arg(it->second, 0, 'f', 0).arg(ago));
    return t;
}

void WaterfallView::drawCursor(QPainter &p, const Geometry &g) const {
    if (!mouse_ || mouse_->x() < g.left || mouse_->x() > g.right) return;
    const double mhz = lo_ + (mouse_->x() - g.left) / (g.right - g.left) * (hi_ - lo_);
    int row = int((mouse_->y() - g.top) / kRowPx);
    if (row >= g.rows()) row = -1;  // debajo de las filas que caben: ninguna
    drawFreqCursor(p, palette(), mouse_->x(), g.top, g.bottom, g.right, cursorText(mhz, row));
}

void WaterfallView::mouseMoveEvent(QMouseEvent *e) {
    mouse_ = e->position();
    update();
    QWidget::mouseMoveEvent(e);
}

void WaterfallView::leaveEvent(QEvent *e) {
    mouse_.reset();
    update();
    QWidget::leaveEvent(e);
}
