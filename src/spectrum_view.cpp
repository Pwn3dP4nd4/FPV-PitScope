// La grafica del analizador de 5,8 GHz (spectrum_view.h), por capas
#include "spectrum_view.h"
#include "analyzer_parts.h"
#include "analyzer_style.h"
#include "channel_names.h"
#include "icons.h"

#include <QContextMenuEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>
#include <cmath>

// ---- grafica ------------------------------------------------------------------------------------------------

SpectrumView::SpectrumView(QWidget *parent) : QWidget(parent) {
    setMinimumHeight(kMinHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);  // el cursor de frecuencia sigue al raton sin pulsar
    sweepClock_.start();
    anim_ = new QTimer(this);
    anim_->setInterval(150);
    connect(anim_, &QTimer::timeout, this, [this] {
        if (isVisible()) update();
    });
}

void SpectrumView::setScanning(bool on) {
    if (on && !scanning_) clear();
    scanning_ = on;
    if (on) anim_->start();
    else anim_->stop();
    update();
}

void SpectrumView::clear() {
    data_ = SurveyData{};
    cellSeq_.clear();
    cellT_.clear();
    head_.clear();
    headT_ = -1;
    periodS_ = 3;
    held_.clear();
    update();
}

void SpectrumView::trackSweep() {
    // seq crece con cada paso medido: una celda cuyo seq ha cambiado se ha vuelto a medir desde la actualizacion
    // anterior (setData tambien llega sin espectro nuevo, al recalcular: ahi no cambia ninguna)
    const qint64 t = sweepClock_.elapsed();
    QVector<int> fresh;
    std::vector<double> gaps;
    for (const auto &b : data_.bins) {
        if (b.seq == 0) continue;
        const int c = int(std::floor(b.mhz));
        const auto it = cellSeq_.find(c);
        if (it != cellSeq_.end() && it.value() == b.seq) continue;
        if (it != cellSeq_.end()) {
            const auto ot = cellT_.find(c);
            if (ot != cellT_.end()) gaps.push_back((t - ot.value()) / 1000.0);
        }
        cellSeq_[c] = b.seq;
        cellT_[c] = t;
        fresh << c;
    }
    if (fresh.isEmpty()) return;
    head_ = fresh;
    headT_ = t;
    if (!gaps.empty()) {  // mediana de lo que han tardado en volver a medirse
        std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
        periodS_ = std::clamp(0.7 * periodS_ + 0.3 * gaps[gaps.size() / 2], 0.5, 30.0);
    }
}

void SpectrumView::setData(const SurveyData &d, const advisor::Advice &a, double lo, double hi,
                           const QStringList &mine) {
    // 156 kHz por bin es mas de lo que se ve: de 1 en 1 MHz (media de potencia, pico y rafagas los maximos)
    data_ = d;
    data_.bins.clear();
    double cell = -1, lin = 0, linNow = 0;
    SpectrumPoint acc{};
    int n = 0;
    const auto flush = [&] {
        if (n == 0) return;
        acc.mhz = cell + 0.5;
        acc.meanDb = float(10 * std::log10(lin / n));
        acc.lastMeanDb = float(10 * std::log10(linNow / n));
        data_.bins.push_back(acc);
    };
    for (const auto &b : d.bins) {
        const double c = std::floor(b.mhz);
        if (c != cell) {
            flush();
            cell = c;
            lin = linNow = 0;
            n = 0;
            acc = SpectrumPoint{};
            acc.peakDb = -100;
        }
        lin += std::pow(10.0, b.meanDb / 10.0);
        linNow += std::pow(10.0, b.lastMeanDb / 10.0);
        acc.peakDb = std::max(acc.peakDb, b.peakDb);
        acc.seq = std::max(acc.seq, b.seq);
        // rafaga: intermitente (pico muy sobre su media); se guarda la parte del tiempo
        if (b.peakDb - b.meanDb > advisor::kBurstPeakOverMean) acc.duty = std::max(acc.duty, b.duty);
        n++;
    }
    flush();
    trackSweep();
    holdPeaks();
    mine_ = mine;
    advice_ = a;
    lo_ = lo;
    hi_ = hi;
    update();
}

void SpectrumView::setPeakHold(bool on) {
    holdOn_ = on;
    held_.clear();
    holdPeaks();
    update();
}

void SpectrumView::setCompare(bool on) {
    reference_.clear();
    if (on)
        for (const auto &b : data_.bins) reference_.insert(int(std::floor(b.mhz)), b.meanDb);
    update();
}

SpectrumView::Change SpectrumView::changeOf(float meanDb, float refDb) {
    if (std::fabs(meanDb - refDb) < kChangeDb) return Change::None;
    return meanDb > refDb ? Change::New : Change::Gone;
}

void SpectrumView::holdPeaks() {
    if (!holdOn_) return;
    for (const auto &b : data_.bins) {
        const int c = int(std::floor(b.mhz));
        const auto it = held_.find(c);
        if (it == held_.end()) held_.insert(c, b.peakDb);
        else it.value() = std::max(it.value(), b.peakDb);
    }
}

int SpectrumView::plotLeft(const QFontMetrics &fm) {
    return std::max({fm.horizontalAdvance(QStringLiteral("40 dB")), fm.horizontalAdvance(tr("Analog")),
                     fm.horizontalAdvance(QStringLiteral("HDZero"))}) + 10;
}

void SpectrumView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());
    const QFontMetrics fm(font());
    Geometry g{fm};
    g.rowH = fm.height() + 4;
    g.left = plotLeft(fm);
    g.right = width() - kPlotRightMargin;
    // barra de barrido arriba del todo; la grafica, debajo
    g.barTop = 7;
    g.barH = 7;
    g.top = g.barTop + g.barH + 14;
    // debajo de la grafica: los MHz, los nombres de los analogicos, sus dos filas y los nombres de los HDZero (cada
    // nombre en su franja: encima de su fila pisaba los MHz del eje, y los de HDZero, la fila de los analogicos).
    // Solo las filas que hay: sin recomendacion (antes de medir) quedaba un hueco vacio, en un movil de casi un tercio
    // de la grafica. La de HDZero va bajo la de los analogicos (drawChannelRows): con ella, las dos
    const bool hdzRow = !advice_.hdzero.empty(), analogRow = hdzRow || !advice_.analog.empty();
    g.plotBottom = height() - fm.height() - 12 - (analogRow ? fm.height() + g.rowH : 0) -
                   (hdzRow ? g.rowH + fm.height() : 0);
    g.lo = lo_;
    g.hi = hi_;
    // geometria del ultimo pintado (menu contextual): eje x y filas de canales
    left_ = g.left;
    right_ = g.right;
    plotBottom_ = g.plotBottom;
    rowH_ = g.rowH;
    rowsTop_ = g.plotBottom + 2 * fm.height() + 6;

    drawAxes(p, g);
    drawPicks(p, g);
    drawSpectrum(p, g);
    drawReference(p, g);
    drawNow(p, g);
    drawHold(p, g);
    drawWifi(p, g);
    drawSweepBar(p, g);
    drawAir(p, g);
    drawChannelRows(p, g);
    drawSpan(p, g);
    drawCursor(p, g);
    drawWaiting(p, g);
}

// en marcha y sin nada medido aun (al empezar o tras Clear): la grafica vacia parecia la app colgada
void SpectrumView::drawWaiting(QPainter &p, const Geometry &g) const {
    if (!scanning_ || !data_.bins.isEmpty()) return;
    const QString text = tr("Sweeping the band...");
    const QRect box(g.left, g.top, g.right - g.left, g.plotBottom - g.top);
    QRect pill = g.fm.boundingRect(text).adjusted(-12, -6, 12, 6);
    pill.moveCenter(box.center());
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(palette().color(QPalette::Text), 20));
    p.drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);
    p.setPen(palette().color(QPalette::Text));
    p.drawText(pill, Qt::AlignCenter, text);
}

void SpectrumView::drawCursor(QPainter &p, const Geometry &g) const {
    if (!mouseX_ || *mouseX_ < g.left || *mouseX_ > g.right) return;
    const double mhz = g.mhz(*mouseX_);
    const auto it = held_.find(int(std::floor(mhz)));
    const std::optional<float> held = it != held_.end() ? std::optional<float>(it.value()) : std::nullopt;
    const auto was = reference_.find(int(std::floor(mhz)));
    const std::optional<float> ref = was != reference_.end() ? std::optional<float>(was.value()) : std::nullopt;
    drawFreqCursor(p, palette(), *mouseX_, g.top, g.plotBottom, g.right, cursorText(mhz, data_.bins, held, ref));
}

QStringList SpectrumView::cursorText(double mhz, const QVector<SpectrumPoint> &cells, std::optional<float> held,
                                     std::optional<float> ref) {
    QStringList t = freqCursorText(mhz, chnames::resolve(mhz).label(), cells, held);
    const auto cell = std::find_if(cells.begin(), cells.end(),
                                   [mhz](const SpectrumPoint &b) { return std::floor(b.mhz) == std::floor(mhz); });
    if (ref && cell != cells.end()) {
        // la diferencia, la de los dos numeros que se leen (avg y reference)
        const int was = int(std::lround(*ref)), diff = int(std::lround(cell->meanDb)) - was;
        t << tr("reference %1 dB (%2)").arg(was).arg((diff > 0 ? QStringLiteral("+") : QString()) + QString::number(diff));
    }
    return t;
}

void SpectrumView::drawSpan(QPainter &p, const Geometry &g) const {
    // el raton fuera del eje (en los margenes): hasta el borde
    const auto s = meter_.span(mouseX_ ? mhzAt(std::clamp(*mouseX_, left_, right_)) : std::nullopt);
    if (!s) return;
    ::drawSpan(p, palette(), g.x(std::max(lo_, s->first)), g.x(std::min(hi_, s->second)), g.top, g.plotBottom, g.left,
               g.right, spanText(s->first, s->second));
}

std::optional<double> SpectrumView::mhzAt(double x) const {
    if (right_ <= left_ || x < left_ || x > right_) return std::nullopt;
    return lo_ + (x - left_) / (right_ - left_) * (hi_ - lo_);
}

void SpectrumView::mouseMoveEvent(QMouseEvent *e) {
    mouseX_ = e->position().x();
    update();
    QWidget::mouseMoveEvent(e);
}

void SpectrumView::mousePressEvent(QMouseEvent *e) {
    const auto mhz = mhzAt(e->position().x());
    if (e->button() != Qt::LeftButton || !mhz) return QWidget::mousePressEvent(e);
    meter_.press(*mhz, e->position().x());
    update();
}

void SpectrumView::mouseReleaseEvent(QMouseEvent *e) {
    const auto mhz = mhzAt(std::clamp(e->position().x(), left_, right_));  // soltar fuera: hasta el borde
    if (e->button() != Qt::LeftButton || !mhz) return QWidget::mouseReleaseEvent(e);
    meter_.release(*mhz, e->position().x());
    update();
}

void SpectrumView::leaveEvent(QEvent *e) {
    mouseX_.reset();
    update();
    QWidget::leaveEvent(e);
}

// rejilla y ejes: la rejilla, el color del texto muy tenue; los textos, el del texto (QPalette::Mid es casi negro
// en tema oscuro: ni la rejilla ni los dB se veian)
int SpectrumView::axisStep(double pxPerMhz, int labelPx) {
    for (int step : {50, 100})
        if (step * pxPerMhz >= labelPx) return step;
    return 200;
}

void SpectrumView::drawAxes(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    QColor grid = pal.color(QPalette::Text);
    grid.setAlpha(70);
    for (int db = 10; db <= 40; db += 10) {
        p.setPen(QPen(grid, 1, Qt::DotLine));
        p.drawLine(QPointF(g.left, g.y(db)), QPointF(g.right, g.y(db)));
        p.setPen(pal.color(QPalette::Text));
        p.drawText(QRectF(0, g.y(db) - g.fm.height() / 2.0, g.left - 4, g.fm.height()), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1 dB").arg(db));
    }
    p.setPen(pal.color(QPalette::Text));
    const int step = axisStep((g.x(hi_) - g.x(lo_)) / std::max(1.0, hi_ - lo_),
                              g.fm.horizontalAdvance(QStringLiteral("5950")) + g.fm.averageCharWidth() * 2);
    for (int f = int(std::ceil(lo_ / step) * step); f <= hi_; f += step) {
        p.drawLine(QPointF(g.x(f), g.plotBottom), QPointF(g.x(f), g.plotBottom + 3));
        p.drawText(QRectF(g.x(f) - 30, g.plotBottom + 3, 60, g.fm.height()), Qt::AlignCenter, QString::number(f));
    }
    p.drawLine(QPointF(g.left, g.plotBottom), QPointF(g.right, g.plotBottom));
}

// recomendados: franja con su ancho; los fijados, mas intensa y con los bordes marcados (de picks: un fijado
// fuera de las bandas elegidas no esta entre los candidatos)
void SpectrumView::drawPicks(QPainter &p, const Geometry &g) const {
    for (const auto &pk : advice_.picks) {
        const double half = advisor::width(pk.r.ch) / 2;
        const QRectF band(QPointF(g.x(std::max(lo_, pk.r.ch.mhz - half)), g.top),
                          QPointF(g.x(std::min(hi_, pk.r.ch.mhz + half)), g.plotBottom));
        if (band.width() <= 0) continue;
        QColor c = pk.r.ch.hdzero ? kHdzColour : kAnalogColour;
        c.setAlpha(pk.pinned ? 80 : 45);
        p.fillRect(band, c);
        if (pk.pinned) {
            c.setAlpha(230);
            p.setPen(QPen(c, 1.5));
            if (pk.r.ch.mhz - half >= lo_) p.drawLine(band.topLeft(), band.bottomLeft());
            if (pk.r.ch.mhz + half <= hi_) p.drawLine(band.topRight(), band.bottomRight());
        }
    }
}

// espectro: rafagas (fondo naranja), picos (linea fina) y media (area)
void SpectrumView::drawSpectrum(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    if (data_.bins.isEmpty()) return;
    for (const auto &b : data_.bins) {
        // fondo naranja mas intenso cuanto mas tiempo hay rafagas
        if (b.mhz < lo_ || b.mhz > hi_ || b.duty < 0.02f) continue;
        p.fillRect(QRectF(QPointF(g.x(b.mhz - 0.5), g.top), QPointF(g.x(b.mhz + 0.5), g.plotBottom)),
                   withAlpha(kBurstColour, 25 + int(std::min(1.f, b.duty * 2) * 70)));
    }
    QPainterPath peak, mean;
    bool first = true;
    double lastX = 0;
    for (const auto &b : data_.bins) {
        if (b.mhz < lo_ || b.mhz > hi_) continue;
        const double x = g.x(b.mhz);
        if (first || g.x(b.mhz) - g.x(b.mhz - 1.5) < x - lastX) {  // hueco (sin datos): empezar otro tramo
            // el que acaba, cerrado abajo: si no, su relleno va en diagonal del final al principio
            if (!first) mean.lineTo(lastX, g.plotBottom);
            peak.moveTo(x, g.y(b.peakDb));
            mean.moveTo(x, g.plotBottom);
        } else {
            peak.lineTo(x, g.y(b.peakDb));
        }
        mean.lineTo(x, g.y(b.meanDb));
        first = false;
        lastX = x;
    }
    if (!first) mean.lineTo(lastX, g.plotBottom);
    p.setPen(QPen(kPeakColour, 1));
    p.drawPath(peak);
    QColor fill = pal.color(QPalette::Highlight);
    p.setPen(QPen(fill, 1.5));
    fill.setAlpha(90);
    p.setBrush(fill);
    p.drawPath(mean);
    p.setBrush(Qt::NoBrush);
}

// "ahora": la ultima pasada sola. Encima de la media si nada cambia; por encima, algo acaba de encenderse; por debajo,
// se ha apagado y la media aun lo recuerda
void SpectrumView::drawNow(QPainter &p, const Geometry &g) const {
    QPainterPath path;
    double prev = -1;
    for (const auto &b : data_.bins) {
        if (b.mhz < lo_ || b.mhz > hi_) continue;
        const QPointF at(g.x(b.mhz), g.y(b.lastMeanDb));
        if (prev >= 0 && b.mhz - prev < 1.5) path.lineTo(at);
        else path.moveTo(at);  // hueco (sin datos): otro tramo
        prev = b.mhz;
    }
    p.setPen(QPen(palette().color(QPalette::Text), 1.2));
    p.drawPath(path);
}

// comparar: la referencia, discontinua, y entre ella y la media, lo que ha cambiado: relleno lo que ha aparecido,
// rayado lo que se ha ido (se distinguen tambien sin el color)
void SpectrumView::drawReference(QPainter &p, const Geometry &g) const {
    if (reference_.isEmpty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);  // columnas pegadas: sin costuras
    for (const auto &b : data_.bins) {
        const auto ref = reference_.find(int(std::floor(b.mhz)));
        if (b.mhz < lo_ || b.mhz > hi_ || ref == reference_.end()) continue;
        const Change c = changeOf(b.meanDb, ref.value());
        if (c == Change::None) continue;
        const QRectF col(QPointF(g.x(b.mhz - 0.5), g.y(std::max(b.meanDb, ref.value()))),
                         QPointF(g.x(b.mhz + 0.5), g.y(std::min(b.meanDb, ref.value()))));
        p.fillRect(col, c == Change::New ? QBrush(withAlpha(kReferenceColour, 170))
                                         : QBrush(kReferenceColour, Qt::BDiagPattern));
    }
    p.restore();
    drawCells(p, g, reference_, kReferenceColour);
}

// retencion de picos: lo mas alto visto en cada MHz
void SpectrumView::drawHold(QPainter &p, const Geometry &g) const {
    if (holdOn_) drawCells(p, g, held_, kHoldColour);
}

// una linea discontinua por el valor (dB) de cada MHz; un hueco sin medir la corta
void SpectrumView::drawCells(QPainter &p, const Geometry &g, const QMap<int, float> &cells, const QColor &c) const {
    QPainterPath path;
    std::optional<int> prev;
    for (auto it = cells.cbegin(); it != cells.cend(); ++it) {
        const double mhz = it.key() + 0.5;
        if (mhz < lo_ || mhz > hi_) continue;
        const QPointF at(g.x(mhz), g.y(it.value()));
        if (prev && it.key() - *prev <= 1) path.lineTo(at);
        else path.moveTo(at);
        prev = it.key();
    }
    p.setPen(QPen(c, 1.5, Qt::DashLine));
    p.drawPath(path);
}

// redes WiFi (las que recuerda el analisis), en la fila bajo los pilotos: barra en los canales que se le han
// visto (seguidos del mismo bloque: una red en 40/80 MHz, una etiqueta) y discontinua por el resto de su bloque
// mientras no se sabe su ancho (sin trafico visto)
void SpectrumView::drawWifi(QPainter &p, const Geometry &g) const {
    const QColor wc = kWifiSeenColour;
    const double y = g.top + g.fm.height() + 6;
    const auto clip = [&](double mhz) { return g.x(std::clamp(mhz, lo_, hi_)); };
    std::vector<WifiLabel> labels;
    for (const auto &grp : advisor::group_wifi(advice_.wifi)) {
        bool unknownWidth = false;
        double blo = grp.lo, bhi = grp.hi;
        for (const auto &w : advice_.wifi)
            if (w.ch >= grp.first && w.ch <= grp.last) {
                unknownWidth = unknownWidth || !w.traffic;
                blo = w.block_lo;
                bhi = w.block_hi;
            }
        if (unknownWidth && bhi >= lo_ && blo <= hi_) {
            p.setPen(QPen(wc, 1, Qt::DashLine));
            p.drawLine(QPointF(clip(blo), y), QPointF(clip(bhi), y));
        }
        if (grp.hi < lo_ || grp.lo > hi_) continue;
        p.fillRect(QRectF(QPointF(clip(grp.lo), y - 2), QPointF(clip(grp.hi), y + 2)), wc);
        labels.push_back({g.x((grp.lo + grp.hi) / 2),
                          QStringLiteral("WiFi ") + wifiGroupText(grp, QStringLiteral("\u2013"), wifiNames_)});
    }
    p.setPen(wc);
    drawWifiLabels(p, std::move(labels), 180, y + 3, g.fm.height());
}

// barra de barrido: cada MHz, del color de la seleccion recien medido y apagandose hasta que vuelve a pasar el
// barrido (periodS_); gris lo que no se mide desde hace mas de 2 pasadas. Donde va ahora, una franja tenue sobre
// la grafica y una raya en la barra por el borde que avanza
void SpectrumView::drawSweepBar(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    QColor track = pal.color(QPalette::Text);
    track.setAlpha(28);
    p.fillRect(QRectF(g.left, g.barTop, g.right - g.left, g.barH), track);
    const qint64 t = sweepClock_.elapsed();
    const QColor hl = kSweepColour;  // azul fijo: el de la seleccion depende del tema (gris o el de acento)
    if (scanning_) {
        for (auto it = cellT_.constBegin(); it != cellT_.constEnd(); ++it) {
            const double mhz = it.key();
            if (mhz + 1 < lo_ || mhz > hi_) continue;
            const double age = (t - it.value()) / 1000.0 / periodS_;
            QColor c = hl;
            if (age > 2) {
                c = pal.color(QPalette::Text);
                c.setAlpha(60);
            } else {
                c.setAlpha(int(255 * std::clamp(1.0 - 0.8 * age, 0.25, 1.0)));
            }
            p.fillRect(QRectF(QPointF(g.x(std::max(lo_, mhz)), g.barTop),
                              QPointF(g.x(std::min(hi_, mhz + 1)), g.barTop + g.barH)),
                       c);
        }
        drawSweepHead(p, g, t);
    }
    // titulo a la izquierda, si cabe
    QFont sf = font();
    sf.setPointSizeF(std::max(6.0, sf.pointSizeF() * 0.8));
    const QFontMetrics sfm(sf);
    p.setFont(sf);
    p.setPen(pal.color(QPalette::Text));
    p.drawText(QRectF(0, g.barTop - 4, g.left - 4, g.barH + 8), Qt::AlignRight | Qt::AlignVCenter,
               sfm.elidedText(tr("Sweep"), Qt::ElideRight, g.left - 6));
    p.setFont(font());
}

void SpectrumView::drawSweepHead(QPainter &p, const Geometry &g, qint64 t) const {
    const QColor hl = kSweepColour;
    const double fade = headT_ < 0 ? 0 : std::clamp(1.0 - (t - headT_) / 1000.0 / periodS_, 0.0, 1.0);
    if (!head_.isEmpty() && fade > 0) {
        QColor band = hl, edge = hl;
        band.setAlpha(int(60 * fade));
        edge.setAlpha(int(200 * fade));
        // solo el tramo de head_ que acaba en lo ultimo medido (el seq mas alto), y su borde ahi: una
        // actualizacion puede cubrir el final de un barrido y el principio del siguiente
        QVector<int> h = head_;
        std::sort(h.begin(), h.end());
        int newest = 0;
        for (int k = 1; k < h.size(); k++)
            if (cellSeq_.value(h[k]) > cellSeq_.value(h[newest])) newest = k;
        {
            int i = newest;
            while (i > 0 && h[i] - h[i - 1] <= 2) i--;
            const double a = std::max(lo_, double(h[i])), b = std::min(hi_, double(h[newest] + 1));
            if (b > a) {
                // estela: transparente por detras y mas intensa hacia el borde que avanza (los pasos van de
                // menos a mas MHz, src/scan_plan.cpp); una franja plana se confundia con un canal recomendado
                QLinearGradient grad(g.x(a), 0, g.x(b), 0);
                QColor clear = band;
                clear.setAlpha(0);
                grad.setColorAt(0, clear);
                grad.setColorAt(1, band);
                p.fillRect(QRectF(QPointF(g.x(a), g.top), QPointF(g.x(b), g.plotBottom)), grad);
                QColor line = edge;
                line.setAlpha(int(110 * fade));
                p.setPen(QPen(line, 1, Qt::DotLine));
                p.drawLine(QPointF(g.x(b), g.top), QPointF(g.x(b), g.plotBottom));
                p.setPen(QPen(edge, 2));
                p.drawLine(QPointF(g.x(b), g.barTop - 2), QPointF(g.x(b), g.barTop + g.barH + 2));
            }
        }
    }
}

// lo que hay en el aire; una etiqueta que pisaria a otra baja una linea (labelLines). Un VTX desviado de su canal
// (chnames::maybeHot): la zona entre su canal y donde esta, en el color de aviso, y un termometro tras su etiqueta
void SpectrumView::drawAir(QPainter &p, const Geometry &g) const {
    struct Label {
        double x;
        QString text;
        QColor colour;
        bool hot;
    };
    const int iconSide = g.fm.height();
    const QPixmap heat = icons::make(icons::Kind::Heat, warnColour()).pixmap(iconSide, iconSide);
    std::vector<Label> labels;
    std::vector<std::pair<double, double>> spans;
    for (const auto &s : data_.pilots) {
        if (!onAir(s) || s.freqMHz < lo_ || s.freqMHz > hi_) continue;
        const QString key = s.airId;
        const bool mine = mine_.contains(key);
        const QString shown = pilotShown(s);  // "R5/A4" mientras no se elija
        const QString t = shown + (s.isDigital() ? QLatin1Char(' ') + digitalTag(s, true) : QString()) +
                          (mine ? QStringLiteral(" \u2713") : QString());
        const QColor c = mine ? goodColour() : badColour();  // tuyo: verde
        const chnames::Drift d = chnames::drift(s);
        const bool hot = chnames::maybeHot(d);
        if (hot) {
            const double x0 = g.x(s.freqMHz - d.mhz), x1 = g.x(s.freqMHz);
            drawDriftZone(p, QRectF(QPointF(std::min(x0, x1), g.top), QPointF(std::max(x0, x1), g.plotBottom)));
        }
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(QPointF(g.x(s.freqMHz), g.top), QPointF(g.x(s.freqMHz), g.plotBottom));
        labels.push_back({g.x(s.freqMHz) + 3, t, c, hot});
        spans.emplace_back(labels.back().x, g.fm.horizontalAdvance(t) + (hot ? iconSide + 2 : 0));
    }
    const std::vector<int> lines = labelLines(spans);
    for (size_t i = 0; i < labels.size(); i++) {
        const double y = g.top + lines[i] * g.fm.height();
        p.setPen(labels[i].colour);
        p.drawText(QPointF(labels[i].x, y + g.fm.ascent()), labels[i].text);
        if (labels[i].hot) p.drawPixmap(QPointF(labels[i].x + g.fm.horizontalAdvance(labels[i].text) + 2, y), heat);
    }
}

// filas de canales: analogicos y HDZero, coloreados por interferencia; recomendados en negrita, fijados con
// chincheta y recuadro grueso
void SpectrumView::drawChannelRows(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    const auto row = [&](const std::vector<advisor::Rating> &rs, int y, const QString &title) {
        if (rs.empty()) return;
        p.setPen(pal.color(QPalette::Text));
        p.drawText(QRectF(0, y, g.left - 4, g.rowH), Qt::AlignRight | Qt::AlignVCenter, title);
        QFont bf = font();
        bf.setBold(true);
        const QFontMetrics bfm(bf);
        for (const auto &r : rs) {
            if (r.ch.mhz < lo_ || r.ch.mhz > hi_) continue;
            bool picked = false;
            for (const auto &pk : advice_.picks) picked = picked || (pk.r.ch.name == r.ch.name && pk.r.ch.hdzero == r.ch.hdzero);
            const bool pinned = isPinned(r.ch);
            const QRectF box(g.x(r.ch.mhz) - 2.5, y + 2, 5, g.rowH - 4);
            drawMark(p, box, ratingMark(r));
            if (picked || pinned) {
                const QString name = QString::fromStdString(r.ch.name);
                // el nombre, en su franja: el analogico encima de su fila, el HDZero debajo de la suya
                const double nameTop = r.ch.hdzero ? y + g.rowH - 2 : y - g.fm.height() + 2;
                p.setFont(bf);
                p.setPen(pal.color(QPalette::Text));
                p.drawText(QRectF(g.x(r.ch.mhz) - 20, nameTop, 40, g.fm.height()), Qt::AlignCenter, name);
                p.setFont(font());
                p.setPen(QPen(pal.color(QPalette::Text), pinned ? 2 : 1));
                p.drawRect(box.adjusted(-1.5, -1.5, 1.5, 1.5));
                const QPointF pinAt(g.x(r.ch.mhz) + bfm.horizontalAdvance(name) / 2.0 + 5, nameTop + g.fm.height() - 1);
                if (pinned) drawPin(p, pinAt, r.ch.hdzero ? kHdzColour : kAnalogColour);
            }
        }
    };
    const int rowsTop = int(rowsTop_);
    row(advice_.analog, rowsTop, tr("Analog"));
    row(advice_.hdzero, rowsTop + g.rowH, QStringLiteral("HDZero"));
}

bool SpectrumView::isPinned(const advisor::Candidate &c) const {
    for (const auto &pk : advice_.picks)
        if (pk.pinned && pk.r.ch.name == c.name && pk.r.ch.hdzero == c.hdzero) return true;
    return false;
}

void SpectrumView::contextMenuEvent(QContextMenuEvent *e) {
    // el canal (o los dos, analogico y HDZero, fuera de las filas) mas cerca del clic
    const double x = e->pos().x(), y = e->pos().y();
    if (x < left_ - 10 || x > right_ + 10 || right_ <= left_ || (advice_.analog.empty() && advice_.hdzero.empty())) {
        QWidget::contextMenuEvent(e);
        return;
    }
    const double mhzPerPx = (hi_ - lo_) / (right_ - left_);
    const double mhz = lo_ + (x - left_) * mhzPerPx;
    const bool inAnalog = y >= rowsTop_ && y < rowsTop_ + rowH_;
    const bool inHdz = y >= rowsTop_ + rowH_ && y < rowsTop_ + 2 * rowH_;
    const double tol = inAnalog || inHdz ? 8 * mhzPerPx : std::max(8 * mhzPerPx, 10.0);
    const auto nearest = [&](const std::vector<advisor::Rating> &rs) -> const advisor::Candidate * {
        const advisor::Candidate *best = nullptr;
        for (const auto &r : rs)
            if (std::abs(r.ch.mhz - mhz) <= tol && (!best || std::abs(r.ch.mhz - mhz) < std::abs(best->mhz - mhz)))
                best = &r.ch;
        return best;
    };
    auto *menu = new QMenu(this);  // popup() y no exec(): en la web (un hilo) pararia la app
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto offer = [&](const advisor::Candidate *c) {
        if (!c) return;
        const QString name = QString::fromStdString(c->name);
        const QString sys = c->hdzero ? QStringLiteral("HDZero") : tr("analog");
        const QString mhzText = QString::number(c->mhz, 'f', 0);
        const bool hdz = c->hdzero;
        QAction *a = menu->addAction(isPinned(*c) ? tr("Unpin %1 (%2, %3 MHz)").arg(name, sys, mhzText)
                                                 : tr("Pin %1 (%2, %3 MHz)").arg(name, sys, mhzText));
        connect(a, &QAction::triggered, this, [this, name, hdz] { emit pinToggled(name, hdz); });
    };
    if (!inHdz) offer(nearest(advice_.analog));
    if (!inAnalog) offer(nearest(advice_.hdzero));
    if (menu->isEmpty()) {
        QAction *a = menu->addAction(tr("Right-click a channel mark to pin it"));
        a->setEnabled(false);
    }
    bool any = false;
    for (const auto &pk : advice_.picks) any = any || pk.pinned;
    menu->addSeparator();
    QAction *all = menu->addAction(tr("Unpin all"));
    all->setEnabled(any);
    connect(all, &QAction::triggered, this, &SpectrumView::unpinAllRequested);
    menu->popup(e->globalPos());
}
