#include "channel_analyzer.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "table_rows.h"
#include "app_name.h"
#include "app_settings.h"
#include "stored_json.h"
#include "collapsible.h"
#include "icons.h"
#include "receiver_picker.h"
#include "channel_names.h"
#include "heats_dialog.h"
#include "pilot_log.h"
#include "spectrum.h"  // kp::fpv_channels()
#include "log.h"
#include "waterfall_view.h"
#include "wifi_scanner.h"
#include "wrap_label.h"
#ifdef Q_OS_WASM
#include "web_save.h"
#else
#include "rotorhazard_link.h"
#endif

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QBuffer>
#include <QFile>
#include <QFontMetrics>
#include <QFrame>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QElapsedTimer>
#include <QSignalBlocker>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QActionGroup>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>

#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
const char kBands[] = "ABEFRL";
// el id de RotorHazard en el selector de mangas ("analyzer/heat"): no es el de ninguna guardada (son UUID)
const QString kRotorHazardHeat = QStringLiteral("rotorhazard");
// MHz analizados a cada lado de los canales elegidos. 15 bastaba para su propio ancho (HDZero: 13.5), pero una senal
// digital que empieza justo debajo del canal mas bajo (un DJI pegado a R1, medido) salia siempre cortada por el
// borde del primer paso y no se reconocia nunca (src/kp_ext/digital_scan.cpp une un corte solo con el paso vecino):
// con 35 hay un paso mas a cada lado que la ve entera
constexpr double kMargin = 35;
// En el aire: un piloto visto en el ultimo minuto (lo que se lista, se recomienda y se marca como mio). Pasado esto,
// el backend aun lo recuerda pero ya no cuenta
constexpr int kOnAirS = 60;
// Seguimiento de carrera: un piloto visto hace menos de esto sigue en el aire. El barrido del espectro va cada ~3 s
// pero los pilotos solo se vuelven a medir cada ~14 s (medido): con "solo los de este barrido" su propia portadora
// contaba como interferencia de su canal (30-40 dB) y como corte en 3 de cada 4 barridos
constexpr int kRaceHoldS = 30;
constexpr int kSideWidth = 220;  // el panel de ajustes, a la izquierda (en un movil en vertical, a todo el ancho)
// en un movil en horizontal, la columna de la izquierda: la recomendacion y los ajustes plegados (setShape)
constexpr int kLandscapeSideWidth = 240;
constexpr int kLandscapeSpectrumHeight = 230;  // y el espectro, al lado: cabe entero en ~330 px (setShape)

QString pilotMhz(const Pilot &p) { return QString::number(p.freqMHz, 'f', 0); }
// como se muestra: su canal ("R5/A4" mientras no se elija cual es) o, si no tiene, sus MHz
QString pilotShown(const Pilot &p) { return p.name.isEmpty() ? pilotMhz(p) : chnames::resolved(p).label(); }
bool onAir(const Pilot &p) { return p.ageS < kOnAirS; }
advisor::Signal toSignal(const Pilot &p) {
    return advisor::Signal{p.freqMHz, p.bwMHz, p.system(), p.name.toStdString(), float(p.snrDb), p.ageS == 0};
}
// el piloto esta en uno de estos canales fijados: es de los mios
bool onPinned(const std::vector<advisor::Candidate> &pins, const Pilot &p) {
    return race::present(pins, {toSignal(p)}) > 0;
}
// que senal digital es, para la grafica ("HDZ") y la lista ("HDZero"); vacio = analogica
QString digitalTag(const Pilot &p, bool shortTag) {
    if (!p.isDigital()) return QString();
    if (p.system() == VideoSystem::HDZero) return shortTag ? QStringLiteral("HDZ") : QStringLiteral("HDZero");
    if (p.system() == VideoSystem::Dji) return QStringLiteral("DJI");
    return shortTag ? QStringLiteral("DIG") : QStringLiteral("digital");
}
// el tipo de una senal ajena, en el informe de carrera: "analog", "HDZero", "DJI" o "digital"
QString intruderKind(const advisor::Signal &s) {
    switch (s.system) {
    case VideoSystem::Analog: return ChannelAnalyzer::tr("analog");
    case VideoSystem::HDZero: return QStringLiteral("HDZero");
    case VideoSystem::Dji: return QStringLiteral("DJI");
    case VideoSystem::OtherDigital: break;
    }
    return QStringLiteral("digital");
}
QString chName(const advisor::Candidate &c) {
    return QString::fromStdString(c.name) + (c.hdzero ? QStringLiteral(" HDZero") : QString());
}


// Numero de pilotos para el auto-inicio: el maximo (todos los fijados) se muestra con un texto ("todos")
class AllSpinBox : public QSpinBox {
public:
    QString allText;
    void setAllText(const QString &t) {  // y vuelve a escribir el valor mostrado (cambio de idioma)
        allText = t;
        lineEdit()->setText(textFromValue(value()));
        updateGeometry();  // el ancho depende del texto (idioma)
    }
    // QSpinBox calcula su ancho con los numeros: se le suma lo que "todos" sea mas ancho que el mas largo
    QSize sizeHint() const override { return widen(QSpinBox::sizeHint()); }
    QSize minimumSizeHint() const override { return widen(QSpinBox::minimumSizeHint()); }

protected:
    QString textFromValue(int v) const override {
        return v == maximum() && !allText.isEmpty() ? allText : QSpinBox::textFromValue(v);
    }
    int valueFromText(const QString &t) const override {
        return t.compare(allText, Qt::CaseInsensitive) == 0 ? maximum() : QSpinBox::valueFromText(t);
    }
    QSize widen(QSize s) const {
        const QFontMetrics fm(font());
        const int extra = fm.horizontalAdvance(allText + QLatin1Char(' ')) -
                          fm.horizontalAdvance(QString::number(std::max(std::abs(minimum()), std::abs(maximum()))));
        if (extra > 0) s.rwidth() += extra;
        return s;
    }
    QValidator::State validate(QString &t, int &pos) const override {
        if (!allText.isEmpty() && allText.startsWith(t, Qt::CaseInsensitive))
            return t.size() == allText.size() ? QValidator::Acceptable : QValidator::Intermediate;
        return QSpinBox::validate(t, pos);
    }
};

Mark ratingMark(const advisor::Rating &r) {
    if (r.busy >= 0 || r.cost >= 8) return Mark::Bad;
    if (r.cost >= 3) return Mark::Warn;
    return Mark::Good;
}
QColor ratingColour(const advisor::Rating &r) { return markColour(ratingMark(r)); }

// reglas WiFi por defecto: las de la UE en Europa (UE, EEE, Reino Unido, Suiza), las de EE. UU. fuera
int defaultRegion() {
    static const QLocale::Territory eu[] = {
        QLocale::Spain, QLocale::Portugal, QLocale::France, QLocale::Germany, QLocale::Italy, QLocale::Netherlands,
        QLocale::Belgium, QLocale::Luxembourg, QLocale::Austria, QLocale::Ireland, QLocale::Denmark, QLocale::Sweden,
        QLocale::Finland, QLocale::Poland, QLocale::Czechia, QLocale::Slovakia, QLocale::Slovenia, QLocale::Hungary,
        QLocale::Romania, QLocale::Bulgaria, QLocale::Greece, QLocale::Croatia, QLocale::Estonia, QLocale::Latvia,
        QLocale::Lithuania, QLocale::Malta, QLocale::Cyprus, QLocale::Norway, QLocale::Iceland, QLocale::Liechtenstein,
        QLocale::Switzerland, QLocale::UnitedKingdom};
    const auto t = QLocale::system().territory();
    for (auto e : eu)
        if (e == t) return 0;
    return 1;
}

// Las muestras de la leyenda del analizador (22x12), como se dibuja cada cosa en el espectro
enum class Swatch {
    Area,     // relleno y borde arriba (nivel medio)
    Line,     // linea (pico reciente)
    DashedV,  // discontinua vertical (piloto en el aire)
    Band,     // fondo/franja (WiFi, canal recomendado)
    Wifi,     // red WiFi: su canal (barra) y el resto de su bloque (discontinua)
    Ramp,     // cascada: la escala de color, del suelo (c: el fondo) a rojo (WaterfallView::levelColour)
    Dots,     // cascada: puntos sueltos (un WiFi)
    Pinned,   // canal fijado: franja con bordes y chincheta
    Sweep,    // barra de barrido: recien medido a la derecha, apagandose hacia atras
    Held,     // discontinua horizontal (retencion de picos)
};

// la marca de canal de la leyenda, como en la grafica (drawMark: su color y, para daltonicos, su forma)
QPixmap markSwatch(Mark m) {
    QPixmap px(22, 12);
    px.fill(Qt::transparent);
    QPainter p(&px);
    drawMark(p, QRectF(9, 1, 5, 10), m);
    return px;
}

// la zona de desvio de un VTX (drawAir y la leyenda): rayada en diagonal y con los bordes marcados. Lisa y
// translucida no se distinguia del fondo naranja de las rafagas (visto con el adaptador, 4 MHz = unos 20 px)
void drawDriftZone(QPainter &p, const QRectF &r) {
    const QColor warn = warnColour();
    QColor tint = warn;
    tint.setAlpha(60);
    p.fillRect(r, tint);
    p.fillRect(r, QBrush(warn, Qt::BDiagPattern));
    p.setPen(QPen(warn, 1.5));
    p.drawLine(r.topLeft(), r.bottomLeft());
    p.drawLine(r.topRight(), r.bottomRight());
}

QPixmap swatch(Swatch kind, const QColor &c) {
    QPixmap px(22, 12);
    px.fill(Qt::transparent);
    QPainter p(&px);
    switch (kind) {
    case Swatch::Area: {
        QColor f = c;
        f.setAlpha(90);
        p.fillRect(0, 3, 22, 9, f);
        p.setPen(QPen(c, 1.5));
        p.drawLine(0, 3, 22, 3);
        break;
    }
    case Swatch::Line:
        p.setPen(QPen(c, 1.5));
        p.drawLine(0, 6, 22, 6);
        break;
    case Swatch::Held:
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(0, 6, 22, 6);
        break;
    case Swatch::DashedV:
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(11, 0, 11, 12);
        break;
    case Swatch::Band:
        p.fillRect(0, 0, 22, 12, c);
        break;
    case Swatch::Pinned: {
        QColor f = c;
        f.setAlpha(80);
        p.fillRect(3, 0, 16, 12, f);
        p.setPen(QPen(c, 1.5));
        p.drawLine(QPointF(3, 0), QPointF(3, 12));
        p.drawLine(QPointF(19, 0), QPointF(19, 12));
        drawPin(p, QPointF(11, 11.5), c);
        break;
    }
    case Swatch::Wifi:
        p.setPen(QPen(c, 1, Qt::DashLine));
        p.drawLine(0, 6, 22, 6);
        p.fillRect(7, 4, 8, 4, c);
        break;
    case Swatch::Sweep: {
        QLinearGradient g(0, 0, 20, 0);
        QColor a = c;
        a.setAlpha(50);
        g.setColorAt(0, a);
        g.setColorAt(1, c);
        p.fillRect(0, 4, 20, 5, g);
        p.setPen(QPen(c, 2));
        p.drawLine(QPointF(20.5, 2), QPointF(20.5, 11));
        break;
    }
    case Swatch::Ramp:
        for (int x = 0; x < 22; x++) p.fillRect(x, 1, 1, 10, WaterfallView::levelColour(1 + x * 26.f / 21, c));
        break;
    case Swatch::Dots:
        for (const QPoint d : {QPoint(2, 1), QPoint(12, 3), QPoint(6, 6), QPoint(16, 8), QPoint(3, 10)})
            p.fillRect(d.x(), d.y(), 5, 2, c);
        break;
    }
    return px;
}
}  // namespace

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
    double cell = -1, lin = 0;
    SpectrumPoint acc{};
    int n = 0;
    const auto flush = [&] {
        if (n == 0) return;
        acc.mhz = cell + 0.5;
        acc.meanDb = float(10 * std::log10(lin / n));
        data_.bins.push_back(acc);
    };
    for (const auto &b : d.bins) {
        const double c = std::floor(b.mhz);
        if (c != cell) {
            flush();
            cell = c;
            lin = 0;
            n = 0;
            acc = SpectrumPoint{};
            acc.peakDb = -100;
        }
        lin += std::pow(10.0, b.meanDb / 10.0);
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
    drawFreqCursor(p, palette(), *mouseX_, g.top, g.plotBottom, g.right, cursorText(mhz, data_.bins, held));
}

QStringList SpectrumView::cursorText(double mhz, const QVector<SpectrumPoint> &cells, std::optional<float> held) {
    return freqCursorText(mhz, chnames::resolve(mhz).label(), cells, held);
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
            peak.moveTo(x, g.y(b.peakDb));
            mean.moveTo(x, g.plotBottom);
        } else {
            peak.lineTo(x, g.y(b.peakDb));
        }
        mean.lineTo(x, g.y(b.meanDb));
        first = false;
        lastX = x;
    }
    p.setPen(QPen(kPeakColour, 1));
    p.drawPath(peak);
    QColor fill = pal.color(QPalette::Highlight);
    p.setPen(QPen(fill, 1.5));
    fill.setAlpha(90);
    p.setBrush(fill);
    p.drawPath(mean);
    p.setBrush(Qt::NoBrush);
}

// retencion de picos: discontinua por lo mas alto visto en cada MHz (un hueco sin medir corta la linea)
void SpectrumView::drawHold(QPainter &p, const Geometry &g) const {
    if (!holdOn_) return;
    QPainterPath path;
    std::optional<int> prev;
    for (auto it = held_.cbegin(); it != held_.cend(); ++it) {
        const double mhz = it.key() + 0.5;
        if (mhz < lo_ || mhz > hi_) continue;
        const QPointF at(g.x(mhz), g.y(it.value()));
        if (prev && it.key() - *prev <= 1) path.lineTo(at);
        else path.moveTo(at);
        prev = it.key();
    }
    p.setPen(QPen(kHoldColour, 1.5, Qt::DashLine));
    p.drawPath(path);
}

// los nombres de los AP cuyo canal principal esta en ese grupo, si se ven desde la tarjeta del equipo
static QString groupNames(const WifiScanner *s, const advisor::WifiGroup &g) {
    return s ? s->names(g.lo + advisor::kWifiOccupied / 2, g.hi - advisor::kWifiOccupied / 2) : QString();
}

// redes WiFi (las que recuerda el analisis), en la fila bajo los pilotos: barra en los canales que se le han
// visto (seguidos del mismo bloque: una red en 40/80 MHz, una etiqueta) y discontinua por el resto de su bloque
// mientras no se sabe su ancho (sin trafico visto)
void SpectrumView::drawWifi(QPainter &p, const Geometry &g) const {
    const QColor wc = kWifiSeenColour;
    const double y = g.top + g.fm.height() + 6;
    const auto clip = [&](double mhz) { return g.x(std::clamp(mhz, lo_, hi_)); };
    QStringList texts;
    std::vector<double> centers, needs;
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
        QString t = grp.first == grp.last ? QStringLiteral("WiFi %1").arg(grp.first)
                                          : QStringLiteral("WiFi %1\u2013%2").arg(grp.first).arg(grp.last);
        if (const QString n = groupNames(wifiNames_, grp); !n.isEmpty()) t += QStringLiteral(" \u00b7 ") + n;
        texts << t;
        centers.push_back(g.x((grp.lo + grp.hi) / 2));
        // con decimales y hacia arriba: al ancho entero de horizontalAdvance, elidedText recorta "WiFi 153" a
        // "WiFi 1..." (medido con el adaptador; y en 1042-1198 de 2124 etiquetas con 4 fuentes)
        needs.push_back(std::ceil(QFontMetricsF(font()).horizontalAdvance(t)));
    }
    // con nombres son largas: cada una sin pisar a la de al lado (medido: dos grupos a 125 px se montaban)
    const std::vector<double> widths = wifinames::label_widths(centers, needs, 180, 6);
    p.setPen(wc);
    for (qsizetype i = 0; i < texts.size(); i++) {
        const QRectF r(centers[i] - widths[i] / 2, y + 3, widths[i], g.fm.height());
        p.drawText(r, Qt::AlignHCenter | Qt::AlignTop, g.fm.elidedText(texts[i], Qt::ElideRight, int(widths[i])));
    }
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
    QMenu menu(this);
    const auto offer = [&](const advisor::Candidate *c) {
        if (!c) return;
        const QString name = QString::fromStdString(c->name);
        const QString sys = c->hdzero ? QStringLiteral("HDZero") : tr("analog");
        const QString mhzText = QString::number(c->mhz, 'f', 0);
        const bool hdz = c->hdzero;
        QAction *a = menu.addAction(isPinned(*c) ? tr("Unpin %1 (%2, %3 MHz)").arg(name, sys, mhzText)
                                                 : tr("Pin %1 (%2, %3 MHz)").arg(name, sys, mhzText));
        connect(a, &QAction::triggered, this, [this, name, hdz] { emit pinToggled(name, hdz); });
    };
    if (!inHdz) offer(nearest(advice_.analog));
    if (!inAnalog) offer(nearest(advice_.hdzero));
    if (menu.isEmpty()) {
        QAction *a = menu.addAction(tr("Right-click a channel mark to pin it"));
        a->setEnabled(false);
    }
    bool any = false;
    for (const auto &pk : advice_.picks) any = any || pk.pinned;
    menu.addSeparator();
    QAction *all = menu.addAction(tr("Unpin all"));
    all->setEnabled(any);
    connect(all, &QAction::triggered, this, &SpectrumView::unpinAllRequested);
    menu.exec(e->globalPos());
}

namespace {
// un boton encendido, con el fondo de resalte (Max hold; en vivo o el historial)
QString checkedButtonStyle() {
    return QStringLiteral("QToolButton:checked { background: palette(highlight); "
                          "color: palette(highlighted-text); border: 1px solid palette(highlight); "
                          "border-radius: %1px; padding: 3px; }")
        .arg(kButtonRadius);
}
}  // namespace

// ---- ventana ------------------------------------------------------------------------------------------------

ChannelAnalyzer::ChannelAnalyzer(Backend *backend, QWidget *parent) : QWidget(parent) {
    auto *page = new QVBoxLayout(this);
    page->setContentsMargins(12, 12, 12, 12);
    page->setSpacing(10);
    page->addLayout(buildHeader());
    auto *h = body_ = new QHBoxLayout;
    page->addLayout(h, 1);

    // en un movil (setShape), plegado al principio: la grafica y la recomendacion se ven sin bajar
    settings_ = new Collapsible(side_ = buildSide(), QStringLiteral("settings"), QStringLiteral("analyzer/settings"),
                                Collapsible::Initial::Closed);
    settings_->setFoldable(false);
    leftColumn_ = new QWidget;
    auto *left = new QVBoxLayout(leftColumn_);
    left->setContentsMargins(0, 0, 0, 0);
    left->addWidget(settings_, 1);  // a lo alto, como siempre; en un movil en horizontal no (placeAnswer)
    left->addStretch(0);
    h->addWidget(leftColumn_);

    auto *main = mainColumn_ = new QVBoxLayout;
    main->addWidget(buildAnswer());
    // encima de cada grafica, su linea: el titulo y, a la derecha, el boton de su leyenda (se abre encima de ella)
    auto *specHead = new QHBoxLayout;
    spectrumTitle_ = new QLabel;
    spectrumTitle_->setObjectName(QStringLiteral("spectrumTitle"));  // las pruebas
    // como el titulo de la cascada (Collapsible): no impone su ancho; en una pantalla estrecha se recorta el final
    spectrumTitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    specHead->addWidget(spectrumTitle_, 1);
    holdBtn_ = new QToolButton;
    holdBtn_->setObjectName(QStringLiteral("peakHold"));
    holdBtn_->setCheckable(true);
    // encendido, con el fondo de resalte (como la seccion elegida en la barra lateral): solo hundido apenas se notaba.
    // Apagado, el del estilo, como los demas botones de la linea
    holdBtn_->setStyleSheet(checkedButtonStyle());
    // la leyenda, la ultima: queda encima de la de la cascada
    exportBtn_ = new QToolButton;
    exportBtn_->setObjectName(QStringLiteral("exportSpectrum"));
    specHead->addWidget(exportBtn_);
    specHead->addWidget(holdBtn_);
    specHead->addWidget(legendButton(kSpectrumLegend, "legendButton"));
    // con icono, como el de la leyenda (del color del tema: tintIcons)
    for (QToolButton *b : {holdBtn_, exportBtn_}) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    main->addLayout(specHead);
    view_ = new SpectrumView;
    main->addWidget(view_, 3);
    waterfall_ = new WaterfallView;
    waterfallBox_ = new Collapsible(waterfall_, QStringLiteral("waterfallBox"), QStringLiteral("analyzer/waterfall"));
    main->addWidget(waterfallBox_, 1);
    waterfallBox_->addToHeader(legendButton(kWaterfallLegend, "waterfallLegendButton"));
    // pestanas bajo la grafica: la recomendacion (con los fijados) y la carrera, en vivo o su historial: lo que ha ido
    // avisando y recomendando, para verlo al final (src/race_history.h)
    tabs_ = new QTabWidget;
    tabs_->setObjectName(QStringLiteral("tabs"));
    tabs_->addTab(buildAdvicePage(), QString());
    raceViews_ = new QStackedWidget;
    raceViews_->addWidget(buildRacePage());
    raceViews_->addWidget(buildHistoryPage());
    tabs_->addTab(raceViews_, QString());
    tabs_->setCornerWidget(buildRaceSwitch());
#ifdef Q_OS_WASM
    // en el navegador, el historial se perdia al recargar la pagina (o al cerrarla Android, o con Update): se guarda
    // en los ajustes (localStorage) y se recupera al abrir. En el escritorio no: las imagenes de los videos flojos
    // (~60 KB cada una) irian al .ini
    history_->keepIn(QStringLiteral("history/session"));
#endif
    main->addWidget(tabs_, 2);
    // las leyendas, encima de su grafica y casi opacas: en la pagina, al final, habia que bajar para encontrarlas,
    // y encima de las pestanas las empujaban fuera de la vista. En este orden: el de sus textos (retranslateLegend)
    legendBox(kSpectrumLegend, "legend", buildSpectrumLegend(), view_);
    legendBox(kWaterfallLegend, "waterfallLegend", buildWaterfallLegend(), waterfall_);
    // con el historial oculto el video de cada piloto no se refresca (updateRace): al abrirlo, lo de ahora
    const auto shown = [this] {
        tabs_->cornerWidget()->setVisible(tabs_->currentIndex() == 1);
        if (historyShown()) history_->refreshPilots();
    };
    connect(tabs_, &QTabWidget::currentChanged, this, shown);
    connect(raceViews_, &QStackedWidget::currentChanged, this, shown);
    shown();
    h->addLayout(main, 1);

    pinned_ = parsePins(appSettings().value("analyzer/pinned").toStringList());
    heatId_ = appSettings().value("analyzer/heat").toString();
#ifndef Q_OS_WASM
    auto *rh = new rotorhazard::Link(this);
    rh_ = rh;
    connect(rh, &rotorhazard::Link::replied, this, &ChannelAnalyzer::rotorHazardReplied);
    connect(rh, &rotorhazard::Link::unreachable, this, &ChannelAnalyzer::rotorHazardLost);
#endif
    reloadHeats();
    connect(view_, &SpectrumView::pinToggled, this, &ChannelAnalyzer::togglePin);
    connect(view_, &SpectrumView::unpinAllRequested, this, [this] { setPins({}); });
    connect(this, &ChannelAnalyzer::runningChanged, view_, &SpectrumView::setScanning);
    connect(holdBtn_, &QToolButton::toggled, view_, &SpectrumView::setPeakHold);
#ifdef Q_OS_WASM
    auto *exportMenu = new QMenu(exportBtn_);
    exportCsvAct_ = exportMenu->addAction(QString(), this, [this] { downloadSpectrum(false); });
    exportPngAct_ = exportMenu->addAction(QString(), this, [this] { downloadSpectrum(true); });
    exportBtn_->setMenu(exportMenu);
    exportBtn_->setPopupMode(QToolButton::InstantPopup);
#else
    connect(exportBtn_, &QToolButton::clicked, this, &ChannelAnalyzer::exportSpectrum);
#endif
    connect(clearBtn_, &QToolButton::clicked, this, &ChannelAnalyzer::clearGraphs);
    connect(this, &ChannelAnalyzer::runningChanged, this, &ChannelAnalyzer::updateClearButton);
    connect(this, &ChannelAnalyzer::runningChanged, waterfall_, [this](bool on) {
        if (on) waterfall_->clear();
    });

    link_ = new SurveyLink(receivers::Task::Analyzer58, backend, this);
    link_->setPrefer(receiver_->prefer());
    link_->setMemory(memory_->currentData().toInt());
    connect(link_, &SurveyLink::surveyUpdated, this, &ChannelAnalyzer::onSurvey);
    connect(link_, &SurveyLink::surveyStopped, this, &ChannelAnalyzer::onStopped);
    connect(link_, &SurveyLink::openChanged, this, &ChannelAnalyzer::updateOpen);
    connect(receiver_, &ReceiverPicker::changed, link_, &SurveyLink::setPrefer);

    retranslate();
    state_->setText(connectFirst());  // hasta el primer estado del backend
    resize(1000, 640);
    recompute();
}

// arriba: el titulo y Empezar; debajo, como va el analisis
QLayout *ChannelAnalyzer::buildHeader() {
    auto *v = new QVBoxLayout;
    v->setSpacing(4);
    auto *row = headRow_ = new QHBoxLayout;
    title_ = makeHeading(kPageTitle);
    startBtn_ = new ActionButton(ActionButton::Action::Start);
    startBtn_->setObjectName(QStringLiteral("start"));
    startBtn_->setEnabled(false);
    startKey_ = pressWith(startBtn_, kStartStopKey);
    connect(startBtn_, &QPushButton::clicked, this, &ChannelAnalyzer::toggle);
    // limpiar las graficas (las dos: espectro y cascada) va con el analisis, al lado de su boton y tan alto como el
    clearBtn_ = new QToolButton;
    clearBtn_->setObjectName(QStringLiteral("clearGraphs"));
    clearBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    // la de Start, no la de la fila: en un movil el titulo se parte en dos lineas y Clear salia alto y estrecho
    clearBtn_->setFixedHeight(kButtonHeight);
    // carrera en curso: se ve en la cabecera, este la pestana que este (en otra, no se notaba). Un estado, no una
    // orden: una etiqueta junto al titulo, con fondo rojo tenue y sin marco (como boton parecia algo que pulsar). Un
    // clic lleva a la pestana de la carrera (eventFilter)
    raceNotice_ = new QLabel;
    raceNotice_->setObjectName(QStringLiteral("raceNotice"));
    raceNotice_->setTextFormat(Qt::RichText);
    raceNotice_->setStyleSheet(QStringLiteral("QLabel#raceNotice { background: %1; border-radius: 10px; "
                                              "padding: 2px 10px; }")
                                   .arg(withAlpha(kAlertColour, 36).name(QColor::HexArgb)));
    raceNotice_->setCursor(Qt::PointingHandCursor);
    raceNotice_->installEventFilter(this);
    raceNotice_->setVisible(false);
    raceNotice_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);  // a la altura del texto, no de la fila
    row->addWidget(title_);
    row->addWidget(raceNotice_, 0, Qt::AlignVCenter);  // en un movil, en otro sitio (placeHeader)
    row->addStretch(1);
    row->addWidget(buildHeat(), 0, Qt::AlignVCenter);  // en un movil, en otro sitio (placeHeat)
    row->addSpacing(8);
    row->addWidget(clearBtn_);
    row->addWidget(startBtn_);
    v->addLayout(row);
    state_ = new QLabel;
    state_->setObjectName(QStringLiteral("state"));  // las pruebas
    state_->setWordWrap(true);
    stateRow_ = new QHBoxLayout;
    stateRow_->addWidget(state_, 1);
    v->addLayout(stateRow_);
    return v;
}

// la respuesta: que canales usar y, debajo, los avisos
QWidget *ChannelAnalyzer::buildAnswer() {
    answerCard_ = new Card;
    auto *v = new QVBoxLayout(answerCard_);
    v->setSpacing(2);
    headline_ = makeHeading(kResult);
    headline_->setObjectName(QStringLiteral("headline"));
    headline_->setTextFormat(Qt::RichText);
    headline_->setWordWrap(true);  // con los pilotos de una manga no cabe en una linea
    summary_ = new QLabel;
    summary_->setObjectName(QStringLiteral("summary"));
    summary_->setWordWrap(true);
    summary_->setTextFormat(Qt::RichText);
    v->addWidget(headline_);
    v->addWidget(summary_);
    return answerCard_;
}

void ChannelAnalyzer::showAnswer(const Answer &a) {
    headline_->setText(a.headline);
    summary_->setText(a.details);
    summary_->setVisible(!a.details.isEmpty());
    answerCard_->setTone(a.tone);
}

// las bandas a analizar: una casilla por banda y, al lado, el desplegable de sus canales
void ChannelAnalyzer::addBandsPanel(QVBoxLayout *side) {
    bandsTitle_ = new QLabel;
    bandsTitle_->setStyleSheet(QStringLiteral("font-weight:bold;"));
    side->addWidget(bandsTitle_);
    const QString saved = appSettings().value("analyzer/bands", QStringLiteral("ABEFR")).toString();
    excluded_ = appSettings().value("analyzer/excluded").toStringList();
    for (const char *b = kBands; *b; b++) {
        auto *row = new QHBoxLayout;
        auto *c = new QCheckBox;
        c->setChecked(saved.contains(QLatin1Char(*b)));
        connect(c, &QCheckBox::toggled, this, &ChannelAnalyzer::bandsChanged);
        // al lado, el desplegable para quitar canales sueltos de la banda
        auto *btn = new QToolButton;
        btn->setObjectName(QStringLiteral("channels:") + QLatin1Char(*b));  // "channels:R"
        btn->setArrowType(Qt::DownArrow);
        btn->setAutoRaise(true);
        const int band = bandBoxes_.size();
        connect(btn, &QToolButton::clicked, this, [this, band, btn] { showChannelMenu(band, btn); });
        bandBoxes_.push_back(c);
        bandBtns_.push_back(btn);
        row->addWidget(c, 1);
        row->addWidget(btn);
        side->addLayout(row);
    }
}

// cuantos pilotos (analogicos, HDZero), HDZero estrecho, reglas WiFi y memoria
void ChannelAnalyzer::addPilotsPanel(QVBoxLayout *side) {
    pilotsTitle_ = new QLabel;
    pilotsTitle_->setStyleSheet(QStringLiteral("font-weight:bold;"));
    side->addWidget(pilotsTitle_);
    auto *g = new QGridLayout;
    analogLbl_ = new QLabel;
    hdzLbl_ = new QLabel;
    nAnalog_ = new QSpinBox;
    nAnalog_->setObjectName(QStringLiteral("analogCount"));
    nHdz_ = new QSpinBox;
    nHdz_->setObjectName(QStringLiteral("hdzeroCount"));
    nAnalog_->setRange(0, 8);
    nHdz_->setRange(0, 8);
    nAnalog_->setValue(appSettings().value("analyzer/analog", 4).toInt());
    nHdz_->setValue(appSettings().value("analyzer/hdzero", 0).toInt());
    for (QSpinBox *s : {nAnalog_, nHdz_})
        connect(s, &QSpinBox::valueChanged, this, [this] {
            if (heatId_.isEmpty()) {  // con manga se parte de los suyos (applyHeatCounts): los de a mano no se tocan
                appSettings().setValue("analyzer/analog", nAnalog_->value());
                appSettings().setValue("analyzer/hdzero", nHdz_->value());
            }
            recompute();
        });
    g->addWidget(analogLbl_, 0, 0);
    g->addWidget(nAnalog_, 0, 1);
    g->addWidget(hdzLbl_, 1, 0);
    g->addWidget(nHdz_, 1, 1);
    narrow_ = new QCheckBox;
    narrow_->setChecked(appSettings().value("analyzer/narrow", false).toBool());
    connect(narrow_, &QCheckBox::toggled, this, &ChannelAnalyzer::narrowChanged);
    g->addWidget(narrow_, 2, 0, 1, 2);
    regionLbl_ = new QLabel;
    region_ = new QComboBox;
    region_->addItem(QString(), 0);  // UE
    region_->addItem(QString(), 1);  // EE. UU. y otros
    region_->setCurrentIndex(qBound(0, appSettings().value("analyzer/region", defaultRegion()).toInt(), 1));
    connect(region_, &QComboBox::currentIndexChanged, this, &ChannelAnalyzer::regionChanged);
    g->addWidget(regionLbl_, 3, 0);
    g->addWidget(region_, 3, 1);
    memoryLbl_ = new QLabel;
    memory_ = new QComboBox;
    for (int n : {5, 10, 20, 40}) memory_->addItem(QString(), n);
    memory_->setCurrentIndex(qBound(0, memory_->findData(appSettings().value("analyzer/memory", 20).toInt()), 3));
    connect(memory_, &QComboBox::currentIndexChanged, this, [this] {
        const int n = memory_->currentData().toInt();
        appSettings().setValue("analyzer/memory", n);
        link_->setMemory(n);
    });

    side->addLayout(g);
}

// modo estrecho de HDZero: los HDZero fijados cambian de ancho y el seguimiento tiene que usar el mismo que la
// recomendacion. Solo vuelven a empezar ellos; lo de los analogicos sigue
void ChannelAnalyzer::narrowChanged(bool on) {
    appSettings().setValue("analyzer/narrow", on);
    if (auto_.running()) {
        moves_.clear();
        const auto pins = pinnedCandidates();
        const auto &hs = race_.health();
        for (int i = 0; i < static_cast<int>(pins.size()) && i < static_cast<int>(hs.size()); i++)
            if (pins[i].hdzero) race_.moved(i, pins[i]);
    }
    recompute();
    updateRace();
}

// normas WiFi (UE / EE. UU.): los bloques cambian, se vuelve a aprender con el ultimo barrido
void ChannelAnalyzer::regionChanged() {
    appSettings().setValue("analyzer/region", region_->currentData().toInt());
    wifiMem_.reset();
    feedWifi();
    recompute();
}

// panel de la izquierda: bandas, pilotos, en el aire y memoria
QWidget *ChannelAnalyzer::buildSide() {
    auto *side = new QVBoxLayout;
    addBandsPanel(side);
    side->addSpacing(8);
    addPilotsPanel(side);
    side->addSpacing(8);
    airTitle_ = new QLabel;
    airTitle_->setStyleSheet(QStringLiteral("font-weight:bold;"));
    {
        auto *row = new QHBoxLayout;
        row->addWidget(airTitle_, 1);
        addPilotBtn_ = new QToolButton;
        addPilotBtn_->setObjectName(QStringLiteral("addPilot"));
        addPilotBtn_->setText(QStringLiteral("+"));
        addPilotBtn_->setPopupMode(QToolButton::InstantPopup);
        addPilotBtn_->setEnabled(false);
        auto *menu = new QMenu(addPilotBtn_);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] { fillAddMenu(menu); });
        addPilotBtn_->setMenu(menu);
        row->addWidget(addPilotBtn_);
        side->addLayout(row);
    }
    air_ = new QListWidget;
    air_->setObjectName(QStringLiteral("onTheAir"));
    air_->setMaximumHeight(110);
    {
        const int h = air_->fontMetrics().height();
        air_->setIconSize(QSize(2 * h, h));  // su estado y, al lado, la chincheta o el termometro (airIcon)
    }
    connect(air_, &QListWidget::itemChanged, this, [this](QListWidgetItem *it) {
        const QString k = it->data(Qt::UserRole).toString();
        mine_.removeAll(k);
        if (it->checkState() == Qt::Checked) mine_ << k;
        recompute();
        // desmarcado y sin verse sale de la lista: despues, no se borra la fila en su propia senal
        QMetaObject::invokeMethod(this, &ChannelAnalyzer::updateAir, Qt::QueuedConnection);
    });
    side->addWidget(air_);
    side->addSpacing(8);
    {
        auto *row = new QHBoxLayout;
        row->addWidget(memoryLbl_);
        row->addWidget(memory_, 1);
        side->addLayout(row);
    }
    receiver_ = new ReceiverPicker(receivers::Task::Analyzer58, "analyzer/receiver");
    receiver_->hide();  // con un C5 enchufado (updateOpen)
    side->addWidget(receiver_);
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    side->addWidget(hint_);
    side->addStretch(1);
    auto *sideW = new QWidget;
    sideW->setLayout(side);
    sideW->setFixedWidth(kSideWidth);
    return sideW;
}

// En compacto, la columna de la grafica arriba (Empezar y la recomendacion se ven al abrir) y los ajustes debajo, a
// todo el ancho: BottomToTop pone el primero (los ajustes) abajo
void ChannelAnalyzer::setShape(ScreenShape shape) {
    const bool on = compact_ = shape != ScreenShape::Desktop;
    const bool landscape = shape == ScreenShape::Landscape;
    retitleGraphs();
    body_->setDirection(shape == ScreenShape::Portrait ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    settings_->setFoldable(on);
    side_->setMinimumWidth(on ? 0 : kSideWidth);
    side_->setMaximumWidth(on ? QWIDGETSIZE_MAX : kSideWidth);
    placeAnswer(landscape);
    // en horizontal, tan alto como cabe debajo de la cabecera (~330 px de pagina): si no, crecia hasta ~370 y el
    // final, con las marcas de los canales, quedaba fuera. La cascada y las pestanas, bajando
    view_->setMinimumHeight(landscape ? kLandscapeSpectrumHeight : SpectrumView::kMinHeight);
    view_->setMaximumHeight(landscape ? kLandscapeSpectrumHeight : QWIDGETSIZE_MAX);
    history_->setCompact(on);
    // encima de las graficas, solo el icono (el texto, en su tooltip): con el texto, en un movil (375 px, 12 pt) los
    // del espectro no caben a lo ancho. Clear, junto al boton del analisis: tampoco cabria con el titulo
    const auto style = on ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
    for (QToolButton *b : {holdBtn_, exportBtn_, clearBtn_}) b->setToolButtonStyle(style);
    for (const Legend &l : legends_)
        if (l.button) l.button->setToolButtonStyle(style);
    placeHeader(shape);
    placeHeat(shape);
}

// La recomendacion: encima del espectro o, en un movil en horizontal, en la columna de la izquierda, encima de los
// ajustes plegados. Debajo de todo eso, al espectro le quedaban ~70 px de los ~330 de alto; al lado de el, se ve
void ChannelAnalyzer::placeAnswer(bool left) {
    auto *leftLayout = static_cast<QVBoxLayout *>(leftColumn_->layout());
    leftLayout->removeWidget(answerCard_);
    mainColumn_->removeWidget(answerCard_);
    if (left) leftLayout->insertWidget(0, answerCard_);
    else mainColumn_->insertWidget(0, answerCard_);
    // arriba los dos, y el hueco debajo: si no, la tarjeta crecia y dejaba los ajustes fuera de la vista
    leftLayout->setStretchFactor(settings_, left ? 0 : 1);
    leftColumn_->setMinimumWidth(left ? kLandscapeSideWidth : 0);
    leftColumn_->setMaximumWidth(left ? kLandscapeSideWidth : QWIDGETSIZE_MAX);
}

// La cabecera. La etiqueta de carrera: junto al titulo no cabe en un movil (el titulo se partia y salia una barra
// horizontal); debajo, delante del estado. En horizontal, una sola linea, sin el titulo (la barra de secciones ya
// dice cual es, con su nombre): la etiqueta y el estado, delante de los botones
void ChannelAnalyzer::placeHeader(ScreenShape shape) {
    for (QBoxLayout *row : {static_cast<QBoxLayout *>(headRow_), static_cast<QBoxLayout *>(stateRow_)}) {
        row->removeWidget(raceNotice_);
        row->removeWidget(state_);
    }
    title_->setVisible(shape != ScreenShape::Landscape);
    if (shape == ScreenShape::Landscape) {
        headRow_->insertWidget(1, raceNotice_, 0, Qt::AlignVCenter);
        headRow_->insertWidget(2, state_, 1);
        return;
    }
    stateRow_->addWidget(state_, 1);
    if (shape == ScreenShape::Portrait) stateRow_->insertWidget(0, raceNotice_, 0, Qt::AlignVCenter);
    else headRow_->insertWidget(1, raceNotice_, 0, Qt::AlignVCenter);
}

// leyenda: muestra dibujada + texto, en dos columnas (espectro | marcas de canal)
// una muestra de leyenda (su dibujo, que se rehace al cambiar los colores: redrawSwatches) y su texto al lado
void ChannelAnalyzer::addSwatch(QGridLayout *lg, int row, int col, std::function<QPixmap()> draw, const char *name) {
    auto *ic = new QLabel;
    if (name) ic->setObjectName(QLatin1String(name));  // las pruebas
    ic->setPixmap(draw());
    swatches_.push_back({ic, std::move(draw)});
    auto *t = new WrapLabel;
    legendText_.push_back(t);
    lg->addWidget(ic, row, col);
    lg->addWidget(t, row, col + 1);
}

namespace {
QGridLayout *legendGrid(QWidget *box) {
    auto *lg = new QGridLayout(box);
    lg->setContentsMargins(0, 2, 0, 2);
    lg->setHorizontalSpacing(6);
    lg->setVerticalSpacing(1);
    return lg;
}
}  // namespace

// la del espectro: lo que se dibuja | las marcas de canal, en dos columnas
QWidget *ChannelAnalyzer::buildSpectrumLegend() {
    auto *box = new QWidget;
    QGridLayout *lg = legendGrid(box);
    const auto add = [&](int row, int col, std::function<QPixmap()> draw, const char *name = nullptr) {
        addSwatch(lg, row, col, std::move(draw), name);
    };
    for (int c : {0, 3}) {
        auto *h = new QLabel;
        QFont f = h->font();
        f.setBold(true);
        h->setFont(f);
        legendText_.push_back(h);
        lg->addWidget(h, 0, c, 1, 2);
    }
    QColor wifi = withAlpha(kBurstColour, 70), recA = kAnalogColour, recH = kHdzColour;
    recA.setAlpha(60);
    recH.setAlpha(60);
    const auto fixed = [](Swatch kind, QColor c) { return [kind, c] { return swatch(kind, c); }; };
    add(1, 0, [box] { return swatch(Swatch::Area, box->palette().color(QPalette::Highlight)); });
    add(2, 0, fixed(Swatch::Line, kPeakColour));
    add(3, 0, fixed(Swatch::Band, wifi));
    add(4, 0, [] { return swatch(Swatch::DashedV, badColour()); });
    add(1, 3, [] { return markSwatch(Mark::Good); }, "swatchClean");
    add(2, 3, [] { return markSwatch(Mark::Warn); }, "swatchSome");
    add(3, 3, [] { return markSwatch(Mark::Bad); }, "swatchBusy");
    add(4, 3, fixed(Swatch::Band, recA));
    add(5, 3, fixed(Swatch::Band, recH));
    add(5, 0, fixed(Swatch::Wifi, kWifiSeenColour));
    add(6, 3, fixed(Swatch::Pinned, kAnalogColour));
    add(6, 0, fixed(Swatch::Sweep, kSweepColour));
    add(7, 0, fixed(Swatch::Held, kHoldColour));
    add(8, 0, [] {  // VTX desviado de su canal (drawAir): la zona de desvio y el termometro
        QPixmap px(22, 12);
        px.fill(Qt::transparent);
        QPainter p(&px);
        drawDriftZone(p, QRectF(0.75, 0, 8, 12));
        p.drawPixmap(10, 0, icons::make(icons::Kind::Heat, warnColour()).pixmap(12, 12));
        return px;
    });
    lg->setColumnMinimumWidth(2, 24);
    lg->setColumnStretch(5, 1);
    return box;
}

// la de la cascada: su escala de color, lo que dibujan un VTX y un WiFi, y los bordes de los canales fijados
QWidget *ChannelAnalyzer::buildWaterfallLegend() {
    auto *box = new QWidget;
    QGridLayout *lg = legendGrid(box);
    addSwatch(lg, 0, 0, [box] { return swatch(Swatch::Ramp, box->palette().color(QPalette::Base)); });
    addSwatch(lg, 1, 0, [] { return swatch(Swatch::Dots, badColour()); });
    addSwatch(lg, 2, 0, [] { return swatch(Swatch::DashedV, kAnalogColour); });
    lg->setColumnStretch(1, 1);
    return box;
}

// pestana Recomendacion: los canales recomendados y los fijados
QWidget *ChannelAnalyzer::buildAdvicePage() {
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(4, 4, 4, 4);
    table_ = new QTreeWidget;
    table_->setObjectName(QStringLiteral("advice"));
    table_->setRootIsDecorated(false);
    table_->setColumnCount(7);
    table_->header()->setStretchLastSection(true);
    showRows(table_, 8);
    connect(table_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int col) {
        if (col != 0) return;
        const QString name = it->data(0, Qt::UserRole).toString();
        const bool hdz = it->data(0, Qt::UserRole + 1).toBool();
        const bool want = it->checkState(0) == Qt::Checked;
        // recompute() rehace la tabla: fuera de la senal de este elemento
        QTimer::singleShot(0, this, [this, name, hdz, want] {
            if (want != isPinned(name, hdz)) togglePin(name, hdz);
        });
    });
    v->addWidget(table_, 1);
    auto *r = new QHBoxLayout;
    pinHint_ = new QLabel;
    pinHint_->setWordWrap(true);
    r->addWidget(pinHint_, 1);
    unpinBtn_ = new QPushButton;
    connect(unpinBtn_, &QPushButton::clicked, this, [this] { setPins({}); });
    r->addWidget(unpinBtn_);
    v->addLayout(r);
    return page;
}

// pestana Carrera: arriba los controles; debajo, a todo lo ancho, lo que pasa (o que hacer); luego la tabla y las
// recomendaciones de mover
QWidget *ChannelAnalyzer::buildRacePage() {
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(4, 4, 4, 4);
    v->addLayout(buildRaceRow());
    raceState_ = new QLabel;
    raceState_->setObjectName(QStringLiteral("raceState"));
    raceState_->setWordWrap(true);
    v->addWidget(raceState_);
    raceTable_ = new QTreeWidget;
    raceTable_->setObjectName(QStringLiteral("raceTable"));
    raceTable_->setRootIsDecorated(false);
    raceTable_->setColumnCount(8);
    raceTable_->header()->setStretchLastSection(true);
    showRows(raceTable_, 8);
    raceTable_->setSelectionMode(QAbstractItemView::NoSelection);
    // clic derecho en una fila: aplicar solo la recomendacion de ese canal
    raceTable_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(raceTable_, &QWidget::customContextMenuRequested, this, &ChannelAnalyzer::raceTableMenu);
    v->addWidget(raceTable_, 1);
    auto *r = new QHBoxLayout;
    raceAdvice_ = new QLabel;
    raceAdvice_->setObjectName(QStringLiteral("raceAdvice"));
    raceAdvice_->setWordWrap(true);
    raceAdvice_->setTextFormat(Qt::RichText);
    r->addWidget(raceAdvice_, 1);
    applyBtn_ = new QPushButton;
    applyBtn_->setObjectName(QStringLiteral("apply"));
    applyBtn_->setVisible(false);
    connect(applyBtn_, &QPushButton::clicked, this, [this] { applyMoves(moves_); });
    r->addWidget(applyBtn_);
    v->addLayout(r);
    return page;
}

// un solo boton para empezar y parar la carrera; su desplegable elige como empieza (ya, o sola cuando estan en el
// aire los pilotos elegidos: 0 = todos los fijados) y si para sola cuando todos han aterrizado. Al lado, cuantos
// pilotos, solo si se espera a ellos
// en vivo o el historial. En la esquina de las pestanas: en una fila de la pagina, le quitaba alto a las tablas
QWidget *ChannelAnalyzer::buildRaceSwitch() {
    auto *box = new QWidget;
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 2);
    row->setSpacing(2);
    auto *which = new QButtonGroup(box);
    liveBtn_ = new QToolButton;
    liveBtn_->setObjectName(QStringLiteral("raceLive"));
    historyBtn_ = new QToolButton;
    historyBtn_->setObjectName(QStringLiteral("raceHistory"));
    for (QToolButton *b : {liveBtn_, historyBtn_}) {
        b->setCheckable(true);
        b->setStyleSheet(checkedButtonStyle());
        which->addButton(b);
        row->addWidget(b);
    }
    liveBtn_->setChecked(true);
    connect(historyBtn_, &QToolButton::toggled, this, [this](bool on) { raceViews_->setCurrentIndex(on ? 1 : 0); });
    return box;
}

QHBoxLayout *ChannelAnalyzer::buildRaceRow() {
    auto *row = new QHBoxLayout;
    raceBtn_ = new ActionButton(ActionButton::Action::Start, ActionButton::Size::Slim);
    raceBtn_->setObjectName(QStringLiteral("race"));
    connect(raceBtn_, &QPushButton::clicked, this, &ChannelAnalyzer::raceButtonClicked);
    auto *menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    auto *how = new QActionGroup(menu);
    startNow_ = menu->addAction(QString());
    startNow_->setObjectName(QStringLiteral("raceNow"));
    startWhenUp_ = menu->addAction(QString());
    startWhenUp_->setObjectName(QStringLiteral("racePilots"));
    for (QAction *a : {startNow_, startWhenUp_}) {
        a->setCheckable(true);
        how->addAction(a);
    }
    (appSettings().value("analyzer/raceStartWhenUp", false).toBool() ? startWhenUp_ : startNow_)->setChecked(true);
    connect(startWhenUp_, &QAction::toggled, this, [this](bool on) {
        appSettings().setValue("analyzer/raceStartWhenUp", on);
        updateRace();
    });
    menu->addSeparator();
    autoStop_ = menu->addAction(QString());
    autoStop_->setCheckable(true);
    autoStop_->setChecked(appSettings().value("analyzer/raceAutoStop", true).toBool());
    connect(autoStop_, &QAction::toggled, this, [](bool on) { appSettings().setValue("analyzer/raceAutoStop", on); });
    raceMenuBtn_ = new ActionMenuButton(raceBtn_, menu);
    raceMenuBtn_->setObjectName(QStringLiteral("raceMode"));
    row->setSpacing(1);  // boton y desplegable, juntos: se ven como uno (1 px, la raya entre los dos)
    row->addWidget(raceBtn_);
    row->addWidget(raceMenuBtn_);
    row->addSpacing(12);
    armLbl_ = new QLabel;
    row->addWidget(armLbl_);
    row->addSpacing(4);
    armCount_ = new AllSpinBox;
    armCount_->setObjectName(QStringLiteral("armCount"));
    // guardado: 0 = todos. El rango (1..fijados) lo pone updateRaceControls
    const int saved = appSettings().value("analyzer/raceAutoPilots", 0).toInt();
    armWanted_ = std::max(0, saved);
    armCount_->setRange(1, 16);
    armCount_->setValue(armWanted_ == 0 ? 16 : armWanted_);
    connect(armCount_, &QSpinBox::valueChanged, this, [this](int v) {
        armWanted_ = v >= armCount_->maximum() ? 0 : v;
        appSettings().setValue("analyzer/raceAutoPilots", armWanted_);
        updateRace();
    });
    row->addWidget(armCount_);
    row->addStretch(1);
    return row;
}

// la manga: sus pilotos y sus canales, guardados (src/heats.h); elegirla fija esos canales. En la cabecera y no en la
// pestana de la carrera: cambia los fijados, la grafica y la recomendacion, no solo la carrera
QWidget *ChannelAnalyzer::buildHeat() {
    heatBox_ = new QWidget;
    auto *row = new QHBoxLayout(heatBox_);
    row->setContentsMargins(0, 0, 0, 0);
    heatLbl_ = new QLabel;
    row->addWidget(heatLbl_);
    row->addSpacing(4);
    heat_ = new QComboBox;
    heat_->setObjectName(QStringLiteral("heat"));
    // un nombre largo no la ensancha: se corta
    heat_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    heat_->setMinimumContentsLength(12);
    connect(heat_, &QComboBox::currentIndexChanged, this, [this](int i) { chooseHeat(heat_->itemData(i).toString()); });
    row->addWidget(heat_);
    heatDot_ = new QLabel;
    heatDot_->setObjectName(QStringLiteral("heatDot"));
    heatState_ = new QLabel;
    heatState_->setObjectName(QStringLiteral("heatState"));
    heatState_->setMinimumWidth(1);  // no impone su ancho a la ventana: en una estrecha se corta
    for (QLabel *l : {heatDot_, heatState_}) l->hide();  // su sitio, segun la pantalla (placeHeat)
    editHeats_ = new QToolButton;
    editHeats_->setObjectName(QStringLiteral("editHeats"));
    connect(editHeats_, &QToolButton::clicked, this, &ChannelAnalyzer::editHeats);
    row->addWidget(editHeats_);
    // tan altos como Empezar y Limpiar, que van al lado
    for (QWidget *w : {static_cast<QWidget *>(heat_), static_cast<QWidget *>(editHeats_)}) w->setFixedHeight(kButtonHeight);
    row->insertWidget(0, heatDot_);
    row->insertWidget(1, heatState_);
    return heatBox_;
}

// En la linea del titulo; en un movil no cabe: en vertical, en su propia linea; en horizontal, en la columna de la
// izquierda, debajo de la respuesta (placeAnswer) y sin su etiqueta
void ChannelAnalyzer::placeHeat(ScreenShape shape) {
    auto *page = static_cast<QVBoxLayout *>(layout());
    auto *left = static_cast<QVBoxLayout *>(leftColumn_->layout());
    for (QBoxLayout *l : {static_cast<QBoxLayout *>(headRow_), static_cast<QBoxLayout *>(page),
                          static_cast<QBoxLayout *>(left)})
        l->removeWidget(heatBox_);
    if (shape == ScreenShape::Desktop) headRow_->insertWidget(headRow_->indexOf(clearBtn_), heatBox_, 0, Qt::AlignVCenter);
    else if (shape == ScreenShape::Portrait) page->insertWidget(1, heatBox_, 0, Qt::AlignLeft);
    else left->insertWidget(1, heatBox_, 0, Qt::AlignLeft);
    // el estado de RotorHazard sale y se va: en el extremo donde sobra sitio, para que no mueva los controles
    auto *row = static_cast<QHBoxLayout *>(heatBox_->layout());
    for (QLabel *l : {heatDot_, heatState_}) row->removeWidget(l);
    const int at = shape == ScreenShape::Desktop ? 0 : row->count();
    row->insertWidget(at, heatDot_);
    row->insertWidget(at + 1, heatState_);
    heatLbl_->setVisible(shape != ScreenShape::Landscape);
    showHeatState();
}

// en un movil la palabra no cabe: solo el circulo
void ChannelAnalyzer::showHeatState() {
    const bool on = heatId_ == kRotorHazardHeat;
    heatDot_->setVisible(on);
    heatState_->setVisible(on && !compact_);
}

// parar lo que este en marcha (la carrera, o la espera); si no, empezar como diga el desplegable
void ChannelAnalyzer::raceButtonClicked() {
    if (auto_.running()) setRace(false);
    else if (auto_.armed()) setArmed(false);
    else if (startWhenUp_->isChecked()) setArmed(true);
    else setRace(true);
}

// clic derecho en una fila de la tabla de carrera: aplicar solo la recomendacion de ese canal, o todas
void ChannelAnalyzer::raceTableMenu(const QPoint &pos) {
    QTreeWidgetItem *it = raceTable_->itemAt(pos);
    if (!it) return;
    const int row = raceTable_->indexOfTopLevelItem(it);
    const auto ms = moves_;  // la tabla se rehace en cada barrido: lo de ahora
    const auto &hs = race_.health();
    QMenu menu(this);
    for (const auto &m : ms) {
        if (m.from != row || m.from >= static_cast<int>(hs.size())) continue;
        const QString t = QStringLiteral("%1 \u2192 %2").arg(QString::fromStdString(hs[m.from].ch.name),
                                                             QString::fromStdString(m.to.name));
        QAction *a = menu.addAction(canApplyAlone(m) ? tr("Apply %1 only").arg(t)
                                                     : tr("Apply %1 only (apply the others first)").arg(t));
        a->setEnabled(canApplyAlone(m));
        // con el menu abierto siguen llegando barridos: solo si sigue recomendada (y cabe sola)
        connect(a, &QAction::triggered, this, [this, m] {
            const auto v = stillValid({m});
            if (!v.empty() && canApplyAlone(v.front())) applyMoves(v);
        });
    }
    if (ms.size() > 1) {
        QAction *all = menu.addAction(tr("Apply all (%1)").arg(ms.size()));
        // todas o ninguna: cada una cuenta con las anteriores ya aplicadas
        connect(all, &QAction::triggered, this, [this, ms] {
            const auto v = stillValid(ms);
            if (v.size() == ms.size()) applyMoves(v);
        });
    }
    if (!menu.isEmpty()) menu.exec(raceTable_->viewport()->mapToGlobal(pos));
}

void ChannelAnalyzer::retranslate() {
    title_->setText(tr("5.8 GHz channels"));
    historyElsewhere_->setText(tr("The history is open in a window of its own."));
    historyBack_->setText(tr("Bring it back here"));
    if (historyWin_) historyWin_->setWindowTitle(historyTitle());
    bandsTitle_->setText(tr("Bands to analyse"));
    updateBandTexts();
    pilotsTitle_->setText(tr("Pilots flying together"));
    analogLbl_->setText(tr("Analog"));
    hdzLbl_->setText(QStringLiteral("HDZero"));
    narrow_->setText(tr("HDZero narrow mode"));
    regionLbl_->setText(tr("WiFi rules"));
    region_->setItemText(0, tr("Europe"));
    region_->setItemText(1, tr("USA and others"));
    region_->setToolTip(tr("Which 5 GHz WiFi channels exist where you fly, and how wide a network on each one can "
                           "be (in Europe, channels 144 and 169-177 do not exist)."));
    memoryLbl_->setText(tr("Remember"));
    for (int i = 0; i < memory_->count(); i++)
        memory_->setItemText(i, tr("last %n sweep(s)", nullptr, memory_->itemData(i).toInt()));
    memory_->setToolTip(tr("How many recent sweeps the graph and the advice average. Fewer: it follows changes "
                           "faster but is noisier. More: steadier, slower to forget."));
    narrow_->setToolTip(tr("HDZero in narrow mode takes about 17 MHz instead of 27: more of them fit."));
    airTitle_->setText(tr("On the air (tick yours)"));
    addPilotBtn_->setToolTip(tr("Add one of your pilots without seeing it yet (while analysing)"));
    air_->setToolTip(tr("Pilots the analyzer has seen. Those on a pinned channel are already yours. Tick the other "
                        "ones that are yours: their channel is not treated as taken and the advice may give them "
                        "another one."));
    updateStartButton();
    hint_->setText(tr("Anything on the air is treated as taken, unless it is on a pinned channel or you tick it "
                      "in the list (only for this analysis). It averages the last sweeps (Remember). No video "
                      "while it runs."));
    state_->setToolTip(tr("Sweep k/N: where it is within the sweeps it remembers. The average slides: it does not "
                          "start over at N."));
    retranslateLegend();
    settings_->setTitle(tr("Bands, pilots and on the air"));
    table_->setHeaderLabels({QString(), tr("System"), tr("Channel"), tr("MHz"), tr("Interference"), tr("Bursts"),
                             tr("Notes")});
    table_->headerItem()->setToolTip(0, tr("Tick to pin the channel you have given to a pilot: it stays in every "
                                           "analysis and the advice only chooses the rest."));
    table_->headerItem()->setToolTip(4, tr("Average interference level across the channel width, in dB above the noise floor."));
    table_->headerItem()->setToolTip(5, tr("Share of the time the channel is hit by intermittent signals (WiFi and similar): they come and go, much stronger than the average, which hides them. 0% = nothing intermittent."));
    tabs_->setTabText(0, tr("Channels"));
    tabs_->setTabText(1, tr("Race"));
    liveBtn_->setText(tr("Live"));
    unpinBtn_->setText(tr("Unpin all"));
    startNow_->setText(tr("Start race now"));
    startNow_->setToolTip(tr("During the race, keeps sweeping and follows each pinned channel: its pilot's signal, "
                             "dropouts, other signals on top of it and interference. Pilots on pinned channels count "
                             "as yours. Suggests a move if a pilot would clearly do better on another free channel."));
    startWhenUp_->setText(tr("Start when the pilots are up"));
    startWhenUp_->setToolTip(tr("Starts the analysis if needed and waits: race tracking starts by itself as soon as "
                                "the chosen number of pilots are on the air on their pinned channels. Press again to "
                                "cancel."));
    raceMenuBtn_->setToolTip(tr("How the race starts, and whether it stops by itself"));
    armLbl_->setText(tr("Pilots:"));
    heatLbl_->setText(tr("Heat:"));
    if (heat_->count() > 0) heat_->setItemText(0, tr("Analysis mode"));
    heat_->setToolTip(tr("A saved group of pilots with their channels: choosing one pins its channels, each with "
                         "its pilot's name."));
    editHeats_->setText(tr("Edit..."));
    editHeats_->setToolTip(tr("Pilots and heats: names, and which channel each pilot flies in each heat."));
    static_cast<AllSpinBox *>(armCount_)->setAllText(tr("all"));
    armCount_->setToolTip(tr("How many pilots on their pinned channels start the race (all = every pinned channel)."));
    autoStop_->setText(tr("Stop when all have landed"));
    autoStop_->setToolTip(tr("Stops race tracking by itself when no pinned pilot has been seen for about a minute "
                             "and a half (VTXs off). A pilot that leaves its VTX on after landing keeps it going."));
    updateHistoryTab(history_->eventCount());
    applyBtn_->setText(tr("Apply"));
    applyBtn_->setToolTip(tr("Pins the new channel instead of the old one (tell the pilot to change it). The other "
                             "channels keep their history."));
    raceTable_->setHeaderLabels({tr("Channel"), tr("MHz"), tr("SNR (median / low)"), tr("Dropouts"), tr("Intruders"),
                                 tr("Interference"), tr("Quality"), tr("Recommendation")});
    raceTable_->headerItem()->setToolTip(7, tr("What to do with each channel: move it (→ new channel, tell the "
                                               "pilot and Apply), or why not. Right-click a row to apply only that "
                                               "one."));
    raceTable_->headerItem()->setToolTip(2, tr("Signal-to-noise ratio of its pilot while seen: the median and the "
                                               "worst moments (10th percentile)."));
    raceTable_->headerItem()->setToolTip(3, tr("Sweeps in which its pilot was missing, between the first and the "
                                               "last time it was seen (take-off and landing do not count)."));
    raceTable_->headerItem()->setToolTip(4, tr("Share of the sweeps in which someone else's signal overlapped its "
                                               "channel."));
    raceTable_->headerItem()->setToolTip(5, tr("Average interference on its channel with its pilot's own signal "
                                               "removed. Interference right under the carrier of a pilot that is "
                                               "transmitting cannot be seen."));
    raceTable_->headerItem()->setToolTip(6, tr("Estimate of its video in dB (higher is better): the worst SNR minus "
                                               "what the channel and the dropouts take away. The worst one is "
                                               "highlighted."));
    recompute();
    updateRace();
}

// los textos de la leyenda, en el orden de buildLegend
void ChannelAnalyzer::retranslateLegend() {
    const QStringList t{tr("Spectrum"), tr("Channel marks"),
                        tr("Average level over the noise floor"), tr("Strongest recent burst"),
                        tr("Bursty interference (WiFi)"), tr("Pilot already on the air"),
                        tr("Clean"), tr("Some interference"), tr("Busy or noisy"),
                        tr("Recommended analog channel"), tr("Recommended HDZero channel"),
                        tr("WiFi seen (dashed: rest of its block while its width is unknown)"),
                        tr("Pinned channel (right-click a mark to pin)"),
                        tr("Sweep: just measured (bright), fading until the next pass"),
                        tr("Max hold: the highest level seen at each frequency"),
                        tr("VTX off its channel, from the channel to where it is (it may be overheating)"),
                        // la de la cascada
                        tr("Strongest moment of each sweep, newest on top (faint blue the floor, red a nearby VTX)"),
                        tr("A continuous band is a VTX; scattered dots, a WiFi (in most rows: with traffic)"),
                        tr("Dashed: the edges of a pinned channel")};
    for (int i = 0; i < legendText_.size() && i < t.size(); i++) legendText_[i]->setText(t[i]);
    retitleGraphs();
    holdBtn_->setText(tr("Max hold"));
    holdBtn_->setToolTip(tr("Keep the highest level seen at each frequency, to catch signals that come and go. "
                            "Click again to stop; turning it on or starting the analysis starts it afresh."));
    exportBtn_->setText(tr("Export..."));
#ifdef Q_OS_WASM
    exportCsvAct_->setText(tr("Data (CSV)"));
    exportPngAct_->setText(tr("Picture of the graph (PNG)"));
#endif
    updateExportButton();
    clearBtn_->setText(tr("Clear"));
    updateClearButton();
    for (const Legend &l : legends_) {
        l.button->setText(tr("Legend"));
        l.button->setToolTip(tr("What each colour and mark on the graph means"));
    }
}

// los titulos de las graficas: en un movil la frase no cabe (se cortaba a media palabra); ahi el nombre y la frase en
// su tooltip, como el texto de los botones de la linea
void ChannelAnalyzer::retitleGraphs() {
    const QString spectrum = tr("Spectrum: level over the noise floor, and the channels");
    const QString waterfall = tr("Waterfall: one row per sweep, newest on top");
    spectrumTitle_->setText(compact_ ? tr("Spectrum") : spectrum);
    spectrumTitle_->setToolTip(compact_ ? spectrum : QString());
    waterfallBox_->setTitle(compact_ ? tr("Waterfall") : waterfall, compact_ ? waterfall : QString());
}

// el boton de una leyenda (que la abre y la cierra: hundido mientras esta abierta)
QToolButton *ChannelAnalyzer::legendButton(size_t i, const char *name) {
    auto *b = legends_[i].button = new QToolButton;
    b->setObjectName(QLatin1String(name));
    b->setCheckable(true);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);  // el icono, del color del tema: tintIcons
    connect(b, &QToolButton::toggled, this, [this, i](bool on) { showLegend(i, on); });
    return b;
}

// la leyenda, cerrada, encima de graph cuando se abra; un clic en ella la cierra y sigue a graph si cambia de tamano
void ChannelAnalyzer::legendBox(size_t i, const char *name, QWidget *content, QWidget *graph) {
    Legend &l = legends_[i];
    l.graph = graph;
    l.box = new QFrame(this);
    l.box->setObjectName(QLatin1String(name));
    l.box->setFrameShape(QFrame::StyledPanel);
    l.box->setAutoFillBackground(true);
    auto *v = new QVBoxLayout(l.box);
    v->setContentsMargins(10, 6, 10, 6);
    v->addWidget(content);
    l.box->hide();
    l.box->installEventFilter(this);
    graph->installEventFilter(this);
    tintIcons();
}

void ChannelAnalyzer::showLegend(size_t i, bool on) {
    const Legend &l = legends_[i];
    if (on) placeLegend(l);
    l.box->setVisible(on);
    if (on) l.box->raise();
}

// encima de su grafica y de su ancho; si sus textos no caben en su alto, baja algo mas. Con la grafica plegada (la
// cascada), justo debajo de su boton y del ancho del espectro
void ChannelAnalyzer::placeLegend(const Legend &l) {
    const bool shown = l.graph->isVisible();
    const int w = shown ? l.graph->width() : view_->width();
    const int x = (shown ? l.graph : view_)->mapTo(this, QPoint(0, 0)).x();
    const int y = shown ? l.graph->mapTo(this, QPoint(0, 0)).y()
                        : l.button->mapTo(this, QPoint(0, l.button->height())).y();
    const int h = l.box->hasHeightForWidth() ? l.box->heightForWidth(w) : l.box->sizeHint().height();
    l.box->setGeometry(QRect(QPoint(x, y), QSize(w, std::max(h, shown ? l.graph->height() : 0))));
}

// el fondo de las leyendas: el de la grafica, casi opaco (se entreve la grafica debajo), y el icono de sus botones;
// del tema que haya
void ChannelAnalyzer::tintIcons() {
    const QColor c = palette().color(QPalette::ButtonText);
    holdBtn_->setIcon(icons::make(icons::Kind::Hold, c, palette().color(QPalette::HighlightedText)));
    exportBtn_->setIcon(icons::make(icons::Kind::Save, c));
    clearBtn_->setIcon(icons::make(icons::Kind::Clear, c));
    for (const Legend &l : legends_) {
        if (l.button) l.button->setIcon(icons::make(icons::Kind::Legend, c));
        if (!l.box) continue;
        QPalette p = l.box->palette();
        p.setColor(QPalette::Window, withAlpha(palette().color(QPalette::Base), 235));
        l.box->setPalette(p);
    }
}

void ChannelAnalyzer::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    if (e->type() == QEvent::PaletteChange) {  // otro tema
        redrawSwatches();
        tintIcons();
    }
    QWidget::changeEvent(e);
}

void ChannelAnalyzer::redrawSwatches() {
    for (const auto &[label, draw] : swatches_) label->setPixmap(draw());
}

void ChannelAnalyzer::refreshColours() {
    redrawSwatches();
    recompute();
    updateRace();
    update();  // las graficas toman los colores al pintar
}

void ChannelAnalyzer::setAdapterOpen(bool open) { link_->setRtlOpen(open); }

void ChannelAnalyzer::addEsp32c5(Backend *c5) {
    link_->addEsp32c5(c5);
}

void ChannelAnalyzer::updateOpen() {
    receiver_->setVisible(link_->canChoose());  // el C5 se enchufa y se desenchufa
    // en marcha, su radio; parado, si hay alguna que pueda (con la preferencia del usuario)
    const bool open = session_.running() ? link_->radioOpen() : link_->canStart();
    bool lostRun;
    if (!session_.setAdapterOpen(open, &lostRun)) return;
    if (lostRun) {
        showStopped(QString(), link_->hasRtl() ? tr("The adapter was disconnected")
                                               : tr("The ESP32-C5 was disconnected"));
        emit runningChanged(false);
        if (link_->canStart()) return updateOpen();  // se perdio su radio, pero hay otra
    }
    startBtn_->setEnabled(open && haveChannels());
    if (!session_.running())
        state_->setText(open ? tr("Ready: choose the bands and press Start analysis.")
                             : connectFirst());
}

// lo que hay que conectar: el adaptador; sin RTL8812BU (la version web), el C5
QString ChannelAnalyzer::connectFirst() const {
    return link_->hasRtl() ? tr("Connect the adapter first.") : tr("Connect the ESP32-C5 first.");
}

QString ChannelAnalyzer::bands() const {
    QString s;
    for (int i = 0; i < bandBoxes_.size(); i++)
        if (bandBoxes_[i]->isChecked()) s += QLatin1Char(kBands[i]);
    return s;
}

std::vector<advisor::Candidate> ChannelAnalyzer::analogCands() const {
    std::vector<advisor::Candidate> out;
    for (auto &c : advisor::analog_channels(bands().toStdString()))
        if (!excluded_.contains(QString::fromStdString(c.name))) out.push_back(c);
    return out;
}

std::vector<advisor::Candidate> ChannelAnalyzer::hdzCands() const {
    std::vector<advisor::Candidate> out;
    for (auto &c : advisor::hdzero_channels(bands().toStdString(), narrow_->isChecked()))
        if (!excluded_.contains(QString::fromStdString(c.name))) out.push_back(c);
    return out;
}

bool ChannelAnalyzer::haveChannels() const { return !analogCands().empty() || !hdzCands().empty(); }

void ChannelAnalyzer::bandsChanged() {
    appSettings().setValue("analyzer/bands", bands());
    appSettings().setValue("analyzer/excluded", excluded_);
    updateBandTexts();
    startBtn_->setEnabled(session_.adapterOpen() && haveChannels());
    if (session_.running()) {  // otra zona que barrer: se empieza de nuevo
        double lo, hi;
        range(lo, hi);
        if (haveChannels()) link_->survey(lo, hi);
        else stop();
    }
    recompute();
    updateRace();
}

void ChannelAnalyzer::setExcluded(const QStringList &names, bool excluded) {
    double lo0, hi0, lo1, hi1;
    range(lo0, hi0);
    const QStringList list = names;  // puede ser excluded_ misma
    for (const QString &n : list) {
        excluded_.removeAll(n);
        if (excluded) excluded_ << n;
    }
    // una banda sin ningun canal queda desmarcada, con sus canales de vuelta: al marcarla otra vez, entera
    bool bandOff = false;
    for (int i = 0; i < bandBoxes_.size(); i++) {
        if (!bandBoxes_[i]->isChecked()) continue;
        QStringList chans;
        bool any = false;
        for (const auto &c : kp::fpv_channels())
            if (c.name[0] == kBands[i]) {
                chans << QString::fromLatin1(c.name);
                any = any || !excluded_.contains(chans.back());
            }
        if (any) continue;
        const QSignalBlocker b(bandBoxes_[i]);
        bandBoxes_[i]->setChecked(false);
        for (const QString &n : chans) excluded_.removeAll(n);
        bandOff = true;
    }
    range(lo1, hi1);
    if (bandOff || lo0 != lo1 || hi0 != hi1) {
        bandsChanged();
        return;
    }
    // la misma zona: no hace falta volver a barrer, solo cambian los candidatos
    appSettings().setValue("analyzer/excluded", excluded_);
    updateBandTexts();
    startBtn_->setEnabled(session_.adapterOpen() && haveChannels());
    recompute();
    updateRace();
}

void ChannelAnalyzer::updateBandTexts() {
    static const char *titles[] = {"A  Boscam A", "B  Boscam B", "E  Boscam E", "F  Fatshark", "R  Raceband", nullptr};
    for (int i = 0; i < bandBoxes_.size(); i++) {
        QString t = titles[i] ? QString::fromLatin1(titles[i]) : tr("L  Low band");
        int total = 0, on = 0;
        for (const auto &c : kp::fpv_channels())
            if (c.name[0] == kBands[i]) {
                total++;
                if (!excluded_.contains(QLatin1String(c.name))) on++;
            }
        if (on < total) t += QStringLiteral("  (%1/%2)").arg(on).arg(total);
        bandBoxes_[i]->setText(t);
        bandBtns_[i]->setEnabled(bandBoxes_[i]->isChecked());
        bandBtns_[i]->setToolTip(on < total ? tr("Channels of this band to analyse: %1 of %2").arg(on).arg(total)
                                            : tr("Choose which channels of this band to analyse"));
    }
}

void ChannelAnalyzer::showChannelMenu(int band, QToolButton *anchor) {
    // ventana emergente (no un QMenu, que se cierra a cada clic): una casilla por canal, Todos y Ninguno
    auto *pop = new QFrame(this, Qt::Popup);
    pop->setObjectName(QStringLiteral("channelMenu"));
    pop->setAttribute(Qt::WA_DeleteOnClose);
    pop->setFrameShape(QFrame::StyledPanel);
    auto *v = new QVBoxLayout(pop);
    v->setContentsMargins(8, 6, 8, 6);
    auto *grid = new QGridLayout;
    QStringList names;
    QVector<QCheckBox *> boxes;
    for (const auto &c : kp::fpv_channels()) {
        if (c.name[0] != kBands[band]) continue;
        const QString name = QString::fromLatin1(c.name);
        auto *cb = new QCheckBox(QStringLiteral("%1  %2 MHz").arg(name).arg(c.mhz, 0, 'f', 0));
        cb->setChecked(!excluded_.contains(name));
        connect(cb, &QCheckBox::toggled, this, [this, name, band, pop](bool on) {
            setExcluded({name}, !on);
            if (!bandBoxes_[band]->isChecked()) pop->close();  // ha quitado el ultimo: la banda se ha desmarcado
        });
        grid->addWidget(cb, boxes.size() % 4, boxes.size() / 4);  // dos columnas de cuatro
        names << name;
        boxes << cb;
    }
    v->addLayout(grid);
    auto *r = new QHBoxLayout;
    auto *all = new QPushButton(tr("All"));
    auto *none = new QPushButton(tr("None"));
    const auto setAll = [this, names, boxes, band, pop](bool on) {
        for (QCheckBox *cb : boxes) {
            const QSignalBlocker b(cb);
            cb->setChecked(on);
        }
        setExcluded(names, !on);
        if (!bandBoxes_[band]->isChecked()) pop->close();
    };
    connect(all, &QPushButton::clicked, this, [setAll] { setAll(true); });
    connect(none, &QPushButton::clicked, this, [setAll] { setAll(false); });
    r->addWidget(all);
    r->addWidget(none);
    v->addLayout(r);
    pop->adjustSize();
    pop->move(anchor->mapToGlobal(QPoint(anchor->width() - pop->width(), anchor->height())));
    pop->show();
}

void ChannelAnalyzer::range(double &lo, double &hi) const {
    lo = 1e9;
    hi = 0;
    // los canales que se analizan: quitar los de un extremo acorta el barrido
    std::vector<advisor::Candidate> cs = analogCands();
    for (const auto &c : hdzCands()) cs.push_back(c);
    for (const auto &c : cs) {
        lo = std::min(lo, c.mhz);
        hi = std::max(hi, c.mhz);
    }
    if (hi == 0) {
        lo = 5645;
        hi = 5945;
    }
    lo -= kMargin;
    hi += kMargin;
}

void ChannelAnalyzer::updateStartButton() {
    const bool on = session_.running();
    startBtn_->setAction(on ? ActionButton::Action::Stop : ActionButton::Action::Start);
    const QString start = tr("Start analysis"), stop = tr("Stop");
    startBtn_->reserveWidthFor({start, stop});
    startBtn_->setText(on ? stop : start);
    startBtn_->setToolTip(QStringLiteral("%1 (%2)").arg(startBtn_->text(), startKey_));
    if (link_) receiver_->setMeasuring(on ? link_->receiver() : receivers::Receiver::None);
    addPilotBtn_->setEnabled(on);
}

void ChannelAnalyzer::toggle() {
    if (session_.running()) {
        stop();
        return;
    }
    double lo, hi;
    range(lo, hi);
    last_ = SurveyData{};
    updateExportButton();
    floor_ = saturation::FloorWatch{};
    airIds_.reset();
    ownSeen_.clear();
    seenT_.clear();
    mine_.clear();  // "mio" vale para un analisis: otro dia, otro piloto puede estar en ese canal
    adviceLogKey_.clear();  // cada analisis empieza su recomendacion en el log
    wifiMem_.reset();
    if (link_->choose() == receivers::Receiver::None) return;  // sin radio (el boton ya estaria apagado)
    session_.start();
    surveyT_ = session_.now();
    lastSweep_ = -1;
    updateAir();
    updateStartButton();
    state_->setText(tr("Analysing %1-%2 MHz...").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0));
    // primero runningChanged: la ventana principal deja lo que usaba esta radio (abandon) antes de pedir el barrido
    emit runningChanged(true);
    link_->setMemory(memory_->currentData().toInt());  // la radio puede tener la del analizador de 2,4 GHz
    link_->survey(lo, hi);
    recompute();
    updateRace();
}

void ChannelAnalyzer::stop() {
    if (!session_.stop()) return;
    showStopped(last_.sweeps > 0 ? tr("Stopped after %n sweep(s).", nullptr, last_.sweeps)
                                 : tr("Ready: choose the bands and press Start analysis."),
                tr("The analysis was stopped"));
    link_->stop();  // su surveyStopped llega en cola: SurveySession lo descuenta
    emit runningChanged(false);
}

// El analisis se ha acabado (ya no esta en marcha): la ventana y la carrera. state vacio: el texto de estado se queda
void ChannelAnalyzer::showStopped(const QString &state, const QString &why) {
    updateStartButton();
    if (!state.isEmpty()) state_->setText(state);
    setArmed(false);
    setRace(false, why);
}

void ChannelAnalyzer::onStopped() {
    if (!session_.onStopped()) return;
    showStopped(tr("Stopped: the receiver went back to scanning or watching."),
                tr("The receiver went back to scanning or watching"));
    emit runningChanged(false);
}

void ChannelAnalyzer::abandon(const QString &why) {
    if (!session_.abandon()) return;
    showStopped(why, why);
    emit runningChanged(false);
}

QVector<ChannelAnalyzer::AirRow> ChannelAnalyzer::airRows() const {
    QVector<AirRow> rows;
    const auto colourOf = [](const Pilot &p) { return p.system() == VideoSystem::HDZero ? kHdzColour : kAnalogColour; };
    const auto textOf = [](const Pilot &p) {
        return QStringLiteral("%1%2 MHz%3")
            .arg(p.name.isEmpty() ? QString() : pilotShown(p) + QStringLiteral("  "), pilotMhz(p),
                 p.isDigital() ? QStringLiteral("  ") + digitalTag(p, false) : QString());
    };
    // en el canal de un piloto de la manga: con su nombre
    const std::vector<advisor::Candidate> pins = pinnedCandidates();
    const auto named = [&](const auto &here, const QString &text) {
        for (int i = 0; i < pinned_.size() && i < int(pins.size()); i++)
            if (!pinned_[i].pilot.isEmpty() && here(pins[size_t(i)])) return pinText(pinned_[i]);
        return text;
    };
    const auto notSeen = [this](const QString &key) {
        const auto t = seenT_.constFind(key);
        return t == seenT_.cend() ? tr("Added by hand: not seen yet")
                                  : tr("Not seen for %1 s").arg(qRound(surveyT_ - *t));
    };
    // los que se ven
    QVector<Pilot> seen;
    for (const auto &p : last_.pilots) {
        if (!onAir(p) || std::any_of(rows.cbegin(), rows.cend(), [&p](const AirRow &r) { return r.key == p.airId; }))
            continue;
        seen << p;
        const chnames::Drift d = chnames::drift(p);
        const QString drift = chnames::maybeHot(d) ? tr("%1 MHz from %2: the VTX may be drifting because it is overheating.")
                                                         .arg((d.mhz > 0 ? QStringLiteral("+") : QString()) +
                                                                  QLocale().toString(d.mhz, 'f', 1),
                                                              d.channel)
                                                   : QString();
        const QString shown = named([&p](const advisor::Candidate &c) { return onPinned({c}, p); }, textOf(p));
        rows << AirRow{p.airId, shown, true, pinnedMine(p), colourOf(p), drift, tr("On the air")};
    }
    // los mios que ya no se ven (o anadidos a mano): siguen en la lista hasta desmarcarlos
    for (const QString &key : mine_) {
        const std::optional<Pilot> p = airIds_.last(key);
        if (!p || pinnedMine(*p) ||
            std::any_of(rows.cbegin(), rows.cend(), [&key](const AirRow &r) { return r.key == key; }))
            continue;
        rows << AirRow{key, textOf(*p), false, false, colourOf(*p), QString(), notSeen(key)};
    }
    // los fijados sin piloto a la vista: cuentan como mios, y se ve que no estan. Si el que se vio en el ya no se ve,
    // con su clave (y su "desde hace")
    for (size_t i = 0; i < pins.size(); i++) {
        const advisor::Candidate &c = pins[i];
        if (std::any_of(seen.cbegin(), seen.cend(), [&](const Pilot &p) { return onPinned({c}, p); })) continue;
        const QString name = QString::fromStdString(c.name);
        QString key = QStringLiteral("pin:") + (c.hdzero ? QStringLiteral("hdz:") : QString()) + name;
        const QString text = QStringLiteral("%1  %2 MHz%3").arg(name).arg(c.mhz, 0, 'f', 0)
                            .arg(c.hdzero ? QStringLiteral("  HDZero") : QString());
        const QString shown = named([&c](const advisor::Candidate &x) { return x.name == c.name && x.hdzero == c.hdzero; }, text);
        QString state = tr("Not seen");
        for (auto t = seenT_.cbegin(); t != seenT_.cend(); ++t) {
            const std::optional<Pilot> p = airIds_.last(t.key());
            if (p && onPinned({c}, *p)) state = notSeen(t.key());
        }
        rows << AirRow{key, shown, false, true, c.hdzero ? kHdzColour : kAnalogColour, QString(), state};
    }
    return rows;
}

namespace {
// El icono de una fila de "En el aire": su estado (en el aire: un punto relleno, del color de "bien"; si no se ve, un
// circulo hueco gris) y al lado la chincheta o el termometro, si los lleva (side: nulo si no)
QIcon airIcon(bool seen, const QIcon &side, const QColor &grey, int px) {
    QPixmap pm(2 * px, px);
    pm.fill(Qt::transparent);
    QPainter g(&pm);
    g.setRenderHint(QPainter::Antialiasing);
    const QRectF dot(px * 0.25, px * 0.25, px * 0.5, px * 0.5);
    if (seen) {
        g.setPen(Qt::NoPen);
        g.setBrush(goodColour());
    } else {
        g.setPen(QPen(grey, std::max(1.0, px / 10.0)));
        g.setBrush(Qt::NoBrush);
    }
    g.drawEllipse(dot);
    if (!side.isNull()) g.drawPixmap(px, 0, side.pixmap(px, px));
    return QIcon(pm);
}
}  // namespace

void ChannelAnalyzer::showAirRow(QListWidgetItem *it, const AirRow &r) {
    if (it->text() != r.text) it->setText(r.text);
    const QColor grey = air_->palette().color(QPalette::Disabled, QPalette::Text);
    const QBrush fg = r.seen ? air_->palette().brush(QPalette::Text) : QBrush(grey);
    if (it->foreground() != fg) it->setForeground(fg);
    // en un canal fijado: la chincheta, como en la grafica y en la carrera (un texto no cabia en el panel).
    // Desviado de su canal: el termometro, que manda sobre la chincheta (cabe un icono); al pasar, las dos cosas
    enum IconKind { NoIcon, PinIcon, HeatIcon };
    const int kind = !r.driftTip.isEmpty() ? HeatIcon : r.pinned ? PinIcon : NoIcon;
    const int look = kind * 2 + (r.seen ? 1 : 0);
    if (it->data(Qt::UserRole + 1).toInt() != look + 1) {
        it->setData(Qt::UserRole + 1, look + 1);
        const QIcon side = kind == HeatIcon  ? icons::make(icons::Kind::Heat, warnColour())
                           : kind == PinIcon ? pinIcon(r.pinColour)
                                             : QIcon();
        it->setIcon(airIcon(r.seen, side, grey, air_->iconSize().height()));
    }
    QStringList tip{r.stateTip};
    if (r.pinned) tip << tr("On a pinned channel: counts as yours");
    else if (!r.seen) tip << tr("Untick to remove it from the list");
    if (!r.driftTip.isEmpty()) tip << r.driftTip;
    if (it->toolTip() != tip.join(QLatin1Char('\n'))) it->setToolTip(tip.join(QLatin1Char('\n')));
    const Qt::ItemFlags f = r.pinned ? (it->flags() & ~Qt::ItemIsUserCheckable) : (it->flags() | Qt::ItemIsUserCheckable);
    if (f != it->flags()) it->setFlags(f);
    // una fila nueva no tiene estado de casilla (y sin el Qt no la dibuja): se pone siempre la primera vez
    const Qt::CheckState cs = r.pinned || mine_.contains(r.key) ? Qt::Checked : Qt::Unchecked;
    if (!it->data(Qt::CheckStateRole).isValid() || it->checkState() != cs) it->setCheckState(cs);
}

void ChannelAnalyzer::updateAir() {
    // Se actualiza en el sitio: reconstruirla cada segundo perdia clics en la casilla y el desplazamiento
    const QVector<AirRow> rows = airRows();
    const QSignalBlocker b(air_);
    // fuera los que ya no estan (y el "(ninguno)")
    for (int i = air_->count() - 1; i >= 0; i--) {
        const QString k = air_->item(i)->data(Qt::UserRole).toString();
        if (std::none_of(rows.cbegin(), rows.cend(), [&k](const AirRow &r) { return r.key == k; }))
            delete air_->takeItem(i);
    }
    for (const AirRow &r : rows) {
        QListWidgetItem *it = nullptr;
        for (int i = 0; i < air_->count() && !it; i++)
            if (air_->item(i)->data(Qt::UserRole).toString() == r.key) it = air_->item(i);
        if (!it) {
            it = new QListWidgetItem(air_);
            it->setData(Qt::UserRole, r.key);
        }
        showAirRow(it, r);
    }
    if (air_->count() == 0) {
        auto *it = new QListWidgetItem(tr("(none)"), air_);
        it->setFlags(Qt::NoItemFlags);
    }
}

void ChannelAnalyzer::fillAddMenu(QMenu *menu) {
    menu->clear();
    const auto add = [this](QMenu *m, const advisor::Candidate &c, const QString &key) {
        QAction *a = m->addAction(QStringLiteral("%1  %2 MHz").arg(QString::fromStdString(c.name)).arg(c.mhz, 0, 'f', 0));
        a->setData(key);
        connect(a, &QAction::triggered, this, [this, key] { addPilot(key); });
    };
    for (const char *b = kBands; *b; b++) {
        QMenu *band = menu->addMenu(tr("Band %1").arg(QLatin1Char(*b)));
        for (const auto &c : advisor::analog_channels(std::string(1, *b)))
            add(band, c, QString::fromStdString(c.name));
    }
    QMenu *hdz = menu->addMenu(QStringLiteral("HDZero"));
    for (const auto &c : advisor::hdzero_channels(kBands, narrow_ && narrow_->isChecked()))
        add(hdz, c, QStringLiteral("hdz:") + QString::fromStdString(c.name));
}

void ChannelAnalyzer::addPilot(const QString &ch) {
    if (!session_.running()) return;
    const bool hdz = ch.startsWith(QLatin1String("hdz:"));
    const QString name = hdz ? ch.mid(4) : ch;
    const auto chans = hdz ? advisor::hdzero_channels(kBands, narrow_ && narrow_->isChecked())
                           : advisor::analog_channels(kBands);
    const auto c = std::find_if(chans.cbegin(), chans.cend(),
                                [&name](const advisor::Candidate &x) { return QString::fromStdString(x.name) == name; });
    if (c == chans.cend()) return;
    Pilot p;
    p.freqMHz = c->mhz;
    p.name = name;
    if (hdz) {
        p.digital = QStringLiteral("hdzero");
        p.bwMHz = c->bw_mhz > 0 ? c->bw_mhz : advisor::kHdzBw;
    } else {
        chnames::choose(name);  // como elegirlo en el desplegable: al verse se llama asi (R3, no "R3/B1")
    }
    chnames::apply(p);
    const QString key = airIds_.add(p);
    if (!mine_.contains(key)) mine_ << key;
    KP_LOGI("analizador: piloto anadido a mano: %s (%s)", qPrintable(ch), qPrintable(key));
    updateAir();
    recompute();
}

namespace {
// Lo medido como CSV: una fila por frecuencia, como llega del barrido (cada 156.25 kHz), en dB sobre el suelo de
// ruido. Cabecera en ingles y punto decimal (arg sin %L no usa el idioma): para hojas de calculo y scripts
QString spectrumCsv(const QVector<SpectrumPoint> &bins) {
    QString out = QStringLiteral("mhz,mean_db,peak_db,duty\n");
    for (const SpectrumPoint &b : bins)
        out += QStringLiteral("%1,%2,%3,%4\n")
                   .arg(b.mhz, 0, 'f', 3)
                   .arg(double(b.meanDb), 0, 'f', 1)
                   .arg(double(b.peakDb), 0, 'f', 1)
                   .arg(double(b.duty), 0, 'f', 2);
    return out;
}
}  // namespace

void ChannelAnalyzer::updateExportButton() {
    const bool any = !last_.bins.isEmpty();
    exportBtn_->setEnabled(any);
    exportBtn_->setToolTip(any ? tr("Save what has been measured: the data as CSV (one row per frequency) or the graph "
                                    "as a PNG picture, to compare it later or send it to the race organiser.")
                               : tr("Nothing measured yet: start the analysis, and after the first sweep you can "
                                    "save the data as CSV or the graph as a PNG picture."));
}

// en carrera, apagado: la radio olvidaria sus pilotos y el seguimiento los daria por caidos
void ChannelAnalyzer::updateClearButton() {
    const bool on = session_.running() && !auto_.running();
    clearBtn_->setEnabled(on);
    clearBtn_->setToolTip(on ? tr("Clear the graphs and the average and sweep again from scratch, without stopping "
                                  "the analysis: to see the band as it is now.")
                          : auto_.running() ? tr("Not during a race: the receiver would forget the pilots it is "
                                                 "following. Stop the race to clear the graphs.")
                                            : tr("Start the analysis to clear the graphs while it runs."));
}

// como al cambiar de bandas (bandsChanged): la radio vuelve a empezar su media y sus pilotos; aqui se olvida lo
// pintado. Lo demas del analisis (memoria WiFi, pilotos mios, suelo, carrera) sigue
void ChannelAnalyzer::clearGraphs() {
    if (!session_.running() || auto_.running()) return;
    double lo, hi;
    range(lo, hi);
    link_->survey(lo, hi);
    last_ = SurveyData{};
    lastSweep_ = -1;
    updateExportButton();
    view_->clear();
    waterfall_->clear();
    state_->setText(tr("Analysing %1-%2 MHz: first sweep...").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0));
    recompute();
    updateRace();
}

QString ChannelAnalyzer::spectrumName() {
    return QStringLiteral("espectro-%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmm")));
}

QByteArray ChannelAnalyzer::spectrumFile(bool png) const {
    if (!png) return spectrumCsv(last_.bins).toUtf8();
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    view_->grab().save(&buf, "PNG");
    return bytes;
}

#ifdef Q_OS_WASM
void ChannelAnalyzer::downloadSpectrum(bool png) {
    webSave(spectrumFile(png), spectrumName() + (png ? QStringLiteral(".png") : QStringLiteral(".csv")),
            png ? "image/png" : "text/csv");
}
#endif

void ChannelAnalyzer::exportSpectrum() {
    const QString fn = QFileDialog::getSaveFileName(this, tr("Export spectrum"),
                                                    QDir::home().filePath(spectrumName() + QStringLiteral(".csv")),
                                                    tr("CSV (*.csv);;PNG picture (*.png)"));
    if (fn.isEmpty()) return;
    QFile f(fn);
    const QByteArray bytes = spectrumFile(fn.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive));
    const bool ok = !bytes.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                    f.write(bytes) == bytes.size() && f.flush();
    if (!ok) {
        KP_LOGW("analizador: no se puede guardar el espectro en %s", qUtf8Printable(fn));
        state_->setText(tr("Could not save %1.").arg(QDir::toNativeSeparators(fn)));
        return;
    }
    KP_LOGI("analizador: espectro guardado en %s", qUtf8Printable(fn));
}

void ChannelAnalyzer::onSurvey(const SurveyData &d) {
    if (!session_.running()) return;
    // el barrido de 2,4 GHz (src/elrs_analyzer.h), de antes de empezar este: no es de aqui
    if (!d.bins.isEmpty() && d.bins.front().mhz < 3000) return;
    session_.onData();
    last_ = d;
    updateExportButton();
    floor_.add(d.sweeps, d.floorDb);
    waterfall_->add(d, qint64(session_.now() * 1000));
    // el mismo nombre que en la ventana principal ("mio" va con Pilot::airId, no con el nombre)
    for (Pilot &p : last_.pilots) chnames::apply(p);
    airIds_.assign(last_.pilots);
    surveyT_ = session_.now();
    rememberOwn();
    for (const Pilot &p : last_.pilots)
        if (onAir(p)) seenT_[p.airId] = surveyT_ - p.ageS;
    // el backend manda el espectro cada segundo, a medio barrido o no: lo que va por barrido, solo con uno nuevo
    const bool newSweep = d.sweeps != lastSweep_;
    lastSweep_ = d.sweeps;
    updateAir();
    if (newSweep) feedWifi();
    double lo, hi;
    range(lo, hi);
    state_->setText(d.sweeps == 0 ? tr("Analysing %1-%2 MHz: first sweep...").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0)
                                  // barrido dentro de la memoria (vuelve a 1 cada N) y el total, informativo
                                  : tr("Analysing %1-%2 MHz: sweep %3/%4 (%5 in total).")
                                        .arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0)
                                        .arg((d.sweeps - 1) % memory_->currentData().toInt() + 1)
                                        .arg(memory_->currentData().toInt()).arg(d.sweeps));
    const bool wasArmed = auto_.armed(), wasRace = auto_.running();
    if (auto_.armed()) checkArmed(raceSignals());
    // empezada ahora (auto-inicio): este barrido ya cuenta
    const bool raceSweep = auto_.running() && (newSweep || !wasRace);
    if (auto_.running()) {
        const std::vector<advisor::Signal> air = raceSignals();
        keepShots(d.shots);
        if (raceSweep) {
            // el espectro tal cual (el monitor quita los fijados) y lo que esta en el aire
            std::vector<advisor::Bin> bins;
            bins.reserve(last_.bins.size());
            for (const auto &x : last_.bins) bins.push_back(advisor::Bin{x.mhz, x.meanDb, x.peakDb, x.duty});
            race_.update(bins, memory_->currentData().toInt(), air, wifiMem_.known(surveyT_));
            logIntruders();
            history_->addSweep(race_.sweeps(), race_.health());
            raceFedT_ = session_.now();
            feedEvidence();
        }
        checkLanded(air);  // por tiempo: en cada actualizacion
    }
    // la recomendacion, con un barrido nuevo o si cambia lo que hay en el aire; si no, solo la grafica (el espectro
    // a medio barrido)
    if (newSweep || raceSweep || airKey() != airKey_ || wasRace != auto_.running()) {
        recompute();
        updateRace();
    } else {
        view_->setData(last_, advice_, lo, hi, mineForView());
        if (auto_.armed() || wasArmed) updateRace();  // "esperando a los pilotos: x de y"
    }
}

QByteArray ChannelAnalyzer::airKey() const {
    // lo que hay en el aire tal como lo usan la recomendacion y el seguimiento (sin la edad, que sube cada segundo)
    QByteArray key;
    for (const Pilot &p : last_.pilots)
        if (onAir(p))
            key += p.airId.toUtf8() + (p.isDigital() ? "d" : "a") + (p.ageS < kRaceHoldS ? "+" : "-") + ';';
    return key;
}

QStringList ChannelAnalyzer::mineForView() const {
    // mios para la grafica: los marcados y los que estan en un canal fijado
    QStringList mine = mine_;
    for (const Pilot &p : last_.pilots)
        if (onAir(p) && pinnedMine(p)) mine << p.airId;
    return mine;
}

QString ChannelAnalyzer::noteText(const advisor::Pick &p, const std::vector<advisor::Wifi> &wifi) const {
    QStringList n;
    if (p.r.busy >= 0 && p.r.busy < seenIdx_.size()) {
        const Pilot &s = last_.pilots[seenIdx_[p.r.busy]];
        n << tr("already in use (%1)").arg(pilotShown(s));
    }
    for (auto k : p.notes) {
        switch (k) {
        case advisor::Note::TooClose: n << tr("closer than ideal to another pilot"); break;
        case advisor::Note::Imd: n << tr("intermodulation from two other pilots lands here"); break;
        case advisor::Note::Partial: n << tr("partly outside the analysed range"); break;
        case advisor::Note::Busy: break;  // ya dicho arriba
        }
    }
    if (p.r.burst > 0.1f) n << tr("WiFi-like bursts nearby");
    if (p.r.wifi >= 0 && p.r.wifi < static_cast<int>(wifi.size())) {
        const advisor::Wifi &w = wifi[p.r.wifi];
        // encima o solo rozando su borde: la parte del canal WiFi que pisa
        const double half = advisor::width(p.r.ch) / 2;
        const double on = std::min(p.r.ch.mhz + half, w.mhz + advisor::kWifiOccupied / 2) -
                          std::max(p.r.ch.mhz - half, w.mhz - advisor::kWifiOccupied / 2);
        if (p.r.wifi_block)
            n << tr("in the block of WiFi %1 (up to %2 MHz): hit if that network uses its whole width")
                     .arg(w.ch).arg(qRound(w.block_hi - w.block_lo));
        else if (on < advisor::kWifiOccupied / 2) n << tr("its edge overlaps WiFi network %1").arg(w.ch);
        else if (!w.now) n << tr("on WiFi network %1 (seen in the last minutes, not right now)").arg(w.ch);
        else if (w.traffic) n << tr("on WiFi network %1 (in use)").arg(w.ch);
        else n << tr("on WiFi network %1 (quiet now, not when it is used)").arg(w.ch);
    }
    return n.join(QStringLiteral("; "));
}

void ChannelAnalyzer::prepare(std::vector<advisor::Bin> &bins, std::vector<advisor::Signal> &seen,
                              std::vector<advisor::Signal> *all) {
    bins.clear();
    seen.clear();
    for (const auto &x : last_.bins) bins.push_back(advisor::Bin{x.mhz, x.meanDb, x.peakDb, x.duty});
    // pilotos vistos en el ultimo minuto que no son mios; seenIdx_ lleva el indice de busy a last_.pilots. Los que
    // estan en un canal fijado tambien son mios (son los del reparto): si no, su propio canal saldria ocupado
    seenIdx_.clear();
    const std::vector<advisor::Candidate> pins = pinnedCandidates();
    const auto own = [&](const Pilot &p) { return mine_.contains(p.airId) || onPinned(pins, p); };
    // los mios, con la SNR mas alta de este rato (ownSeen_): en la media del espectro siguen sus bandas laterales de
    // cuando estaban fuertes. Medido con el adaptador (2026-12-20, B7 fijado): 52 dB y luego una lectura de 13; con
    // la floja su canal marco 6,1 dB y salieron redes WiFi falsas a los lados (165 y 173), que la carrera contaba
    const auto ownSignal = [this](const Pilot &p) {
        advisor::Signal s = toSignal(p);
        const auto o = ownSeen_.constFind(p.airId);
        if (o != ownSeen_.cend()) s.snr_db = std::max(s.snr_db, o->peak);
        return s;
    };
    std::vector<advisor::Signal> recent;  // todos: el nivel con que se tapa a uno mio no sale de un vecino
    for (const Pilot &p : last_.pilots)
        if (onAir(p)) recent.push_back(own(p) ? ownSignal(p) : toSignal(p));
    if (all) *all = recent;
    for (int i = 0; i < last_.pilots.size(); i++) {
        const Pilot &p = last_.pilots[i];
        if (!onAir(p)) continue;
        if (own(p)) {
            // mis pilotos: su propia senal (y sus bandas laterales) no es interferencia (advisor::mask_signal)
            advisor::mask_signal(bins, ownSignal(p), recent);
            continue;
        }
        seen.push_back(toSignal(p));
        seenIdx_.push_back(i);
    }
    // mis pilotos que la radio ya no lista: siguen emitiendo. Medido con el adaptador (2026-12-20, B7 fijado, la
    // antena tapada): sin video dejo de listarse a los 3 barridos y su canal marcaba 38 dB de interferencia (con el
    // C5, 39,9). Con la SNR mas alta de este rato, como el seguimiento de la carrera (race::Monitor)
    for (const OwnSeen &o : std::as_const(ownSeen_)) {
        const bool listed = std::any_of(last_.pilots.cbegin(), last_.pilots.cend(),
                                        [&o](const Pilot &p) { return onAir(p) && p.airId == o.p.airId; });
        if (listed || !own(o.p)) continue;
        advisor::Signal s = toSignal(o.p);
        s.snr_db = o.peak;
        advisor::mask_signal(bins, s, recent);
    }
}

void ChannelAnalyzer::rememberOwn() {
    const std::vector<advisor::Candidate> pins = pinnedCandidates();
    for (const Pilot &p : last_.pilots) {
        if (!onAir(p) || !(mine_.contains(p.airId) || onPinned(pins, p))) continue;
        const double t = surveyT_ - p.ageS;
        OwnSeen &o = ownSeen_[p.airId];
        if (p.snrDb >= o.peak || t - o.peakT >= kOnAirS) {
            o.peak = float(p.snrDb);
            o.peakT = t;
        }
        o.p = p;
        o.t = t;
    }
    for (auto it = ownSeen_.begin(); it != ownSeen_.end();)
        it = surveyT_ - it->t >= kOnAirS ? ownSeen_.erase(it) : std::next(it);
}

advisor::Region ChannelAnalyzer::region() const {
    return region_ && region_->currentData().toInt() == 1 ? advisor::Region::Us : advisor::Region::Eu;
}

void ChannelAnalyzer::feedWifi() {
    if (last_.bins.isEmpty()) return;
    std::vector<advisor::Bin> bins;
    std::vector<advisor::Signal> seen, all;
    prepare(bins, seen, &all);
    // lo que tapa cualquier piloto (tambien uno mio) no es un WiFi
    wifiMem_.update(advisor::find_wifi(bins, region(), all), all, surveyT_);
}

void ChannelAnalyzer::recompute() {
    if (!view_) return;
    std::vector<advisor::Bin> bins;
    std::vector<advisor::Signal> seen;
    prepare(bins, seen);
    // las redes WiFi que recuerda este analisis (un AP callado se ve a ratos), no solo las del ultimo barrido
    const std::vector<advisor::Wifi> wifi = wifiMem_.known(surveyT_);
    const bool haveData = !bins.empty();
    QElapsedTimer t;
    t.start();
    advisor::Advice a = haveData ? advisor::advise(bins, seen, analogCands(), hdzCands(), nAnalog_->value(),
                                                         nHdz_->value(), &wifi, pinnedCandidates())
                                       : pinnedOnlyAdvice();
    if (!heatId_.isEmpty())  // vienen por frecuencia: los de la manga, juntos y los primeros
        std::stable_partition(a.picks.begin(), a.picks.end(), [](const advisor::Pick &p) { return p.pinned; });
    better_ = haveData && !heatId_.isEmpty() && race_.health().empty() ? betterChannels(bins, seen, wifi, a)
                                                                      : QMap<QString, QString>();
    if (t.elapsed() > 100) KP_LOGW("analizador: recomendar ha tardado %lld ms", static_cast<long long>(t.elapsed()));
    recomputes_++;
    advice_ = a;
    airKey_ = airKey();
    double lo, hi;
    range(lo, hi);
    view_->setData(last_, a, lo, hi, mineForView());
    waterfall_->setAxis(lo, hi, a);

    updatePinHint();
    const QSignalBlocker block(table_);  // las casillas de fijar: solo los clics del usuario
    table_->clear();
    if (!haveData) {
        showUnmeasured(a);
        return;
    }
    // los marcados como mios (sin canal fijado) se tratan como si no estuvieran: su canal queda libre y se reparten
    // con los demas. Se dice en que canal recomendado estan ya y cuales tienen que cambiar (o fijarse si se quedan)
    QStringList mineShown;
    std::vector<advisor::Signal> mine;
    for (const Pilot &p : last_.pilots) {
        if (!onAir(p) || pinnedMine(p) || !mine_.contains(p.airId)) continue;
        mineShown << pilotShown(p);
        mine.push_back(toSignal(p));
    }
    // y los que ya no se ven (o anadidos a mano): donde se vieron por ultima vez, o su canal
    for (const QString &key : mine_) {
        const bool seen = std::any_of(last_.pilots.cbegin(), last_.pilots.cend(),
                                      [&key](const Pilot &p) { return onAir(p) && p.airId == key; });
        const std::optional<Pilot> p = seen ? std::nullopt : airIds_.last(key);
        if (!p || pinnedMine(*p)) continue;
        mineShown << pilotShown(*p);
        mine.push_back(toSignal(*p));
    }
    const std::vector<std::vector<int>> on = race::already_on(a.picks, mine);
    QStringList toMove;  // los mios que no estan en ningun recomendado
    for (int k = 0; k < mineShown.size(); k++)
        if (std::none_of(on.begin(), on.end(), [k](const std::vector<int> &v) {
                return std::find(v.begin(), v.end(), k) != v.end();
            }))
            toMove << mineShown[k];
    for (size_t i = 0; i < a.picks.size(); i++) {
        QStringList here;
        for (int k : on[i]) here << mineShown[k];
        addPickSection(a.picks, i);
        addAdviceRow(a.picks[i], a.wifi, here);
    }
    for (int c = 0; c < 6; c++) table_->resizeColumnToContents(c);
    showAnswer(answerFor(a, toMove));
    logAdvice(a, toMove);
}

namespace {
QString pinKey(const QString &name, bool hdz) { return (hdz ? QStringLiteral("hdz:") : QString()) + name; }
}  // namespace

QMap<QString, QString> ChannelAnalyzer::betterChannels(const std::vector<advisor::Bin> &bins,
                                                       const std::vector<advisor::Signal> &seen,
                                                       const std::vector<advisor::Wifi> &wifi,
                                                       const advisor::Advice &a) const {
    QMap<QString, QString> out;
    // el mejor libre y limpio de estos, con los demas donde estan (tambien los recomendados para mas pilotos: el mismo
    // canal no puede ser para dos)
    std::vector<advisor::Candidate> taken;
    for (const advisor::Pick &p : a.picks) taken.push_back(p.r.ch);
    const auto best = [&](const std::vector<advisor::Candidate> &from, bool hdz,
                          const std::vector<advisor::Candidate> &rest) -> std::optional<advisor::Candidate> {
        const auto same = std::count_if(rest.begin(), rest.end(), [hdz](const auto &c) { return c.hdzero == hdz; });
        const int n = int(same) + 1, others = int(rest.size() - size_t(same));
        const std::vector<advisor::Candidate> none;
        const advisor::Advice alt = advisor::advise(bins, seen, hdz ? none : from, hdz ? from : none, hdz ? others : n,
                                                    hdz ? n : others, &wifi, rest);
        for (const advisor::Pick &q : alt.picks)
            if (!q.pinned && alt.complete && ratingMark(q.r) == Mark::Good) return q.r.ch;
        return std::nullopt;
    };
    for (const advisor::Pick &p : a.picks) {
        if (!p.pinned || ratingMark(p.r) != Mark::Bad) continue;
        const bool hdz = p.r.ch.hdzero;
        const auto at = std::find_if(taken.begin(), taken.end(), [&](const advisor::Candidate &c) {
            return c.name == p.r.ch.name && c.hdzero == hdz;
        });
        if (at == taken.end()) continue;
        std::vector<advisor::Candidate> rest = taken;
        rest.erase(rest.begin() + (at - taken.begin()));
        const std::vector<advisor::Candidate> all = hdz ? hdzCands() : analogCands();
        const QString key = pinKey(QString::fromStdString(p.r.ch.name), hdz);
        // el que ya se decia, mientras valga: con varios parecidos, el mejor cambia de un barrido a otro
        std::vector<advisor::Candidate> said;
        std::copy_if(all.begin(), all.end(), std::back_inserter(said), [&](const advisor::Candidate &c) {
            return QString::fromStdString(c.name) == better_.value(key);
        });
        std::optional<advisor::Candidate> to = said.empty() ? std::nullopt : best(said, hdz, rest);
        if (!to) to = best(all, hdz, rest);
        if (!to) continue;
        out[key] = QString::fromStdString(to->name);
        *at = *to;  // los siguientes cuentan con este ya cambiado
    }
    return out;
}

// la columna de fijar y lo que dice debajo: con manga, los canales los pone ella (sin casillas)
void ChannelAnalyzer::updatePinHint() {
    const bool heat = !heatId_.isEmpty();
    table_->headerItem()->setText(0, heat ? QString() : tr("Pin"));
    pinHint_->setText(heat ? tr("The heat sets these channels. Raise the number of pilots flying together to get "
                                "channels for more.")
                           : tr("Tick a row to pin its channel; right-click a channel mark on the graph to pin any "
                                "other. Pinned channels are kept between analyses."));
    unpinBtn_->setVisible(!heat);
}

advisor::Advice ChannelAnalyzer::pinnedOnlyAdvice() const {
    // sin barridos todavia (recien abierta): los fijados se ven igual, en la grafica y en la tabla, sin medir
    advisor::Advice a;
    for (const auto &c : pinnedCandidates()) {
        advisor::Pick pk;
        pk.r.ch = c;
        pk.pinned = true;
        a.picks.push_back(pk);
    }
    return a;
}

namespace {
// un canal en el resumen: una pastilla del color de su sistema (el de la franja de la grafica), translucida para que
// el texto se lea con cualquier tema. El texto enriquecido de QLabel no redondea esquinas.
QString pinLabel(const QString &name, bool hdz) {
    const QColor c = hdz ? kHdzColour : kAnalogColour;
    return QStringLiteral("<span style='background-color:rgba(%1,%2,%3,70)'>&nbsp;<b>%4</b>%5&nbsp;</span>")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(name, hdz ? QStringLiteral(" HDZero") : QString());
}
}  // namespace

QStringList ChannelAnalyzer::pinnedLabels() const {
    QStringList l;
    for (const Pin &p : pinned_) {
        const heats::Pilot *who = heats::pilot(roster_, p.pilot);
        l << pinLabel(p.name, p.hdzero) + (who ? QLatin1Char(' ') + who->name.toHtmlEscaped() : QString());
    }
    return l;
}

void ChannelAnalyzer::addPickSection(const std::vector<advisor::Pick> &picks, size_t i) {
    if (heatId_.isEmpty() || (i > 0 && picks[i].pinned == picks[i - 1].pinned)) return;
    auto *it = new QTreeWidgetItem(table_, {picks[i].pinned ? tr("In the heat (%1)").arg(pinned_.size())
                                                            : tr("Recommended for more pilots")});
    it->setFlags(Qt::ItemIsEnabled);
    it->setFirstColumnSpanned(true);
    QFont bold = table_->font();
    bold.setBold(true);
    it->setFont(0, bold);
}

QTreeWidgetItem *ChannelAnalyzer::addPickRow(const advisor::Pick &p) {
    const QString name = QString::fromStdString(p.r.ch.name);
    auto *it = new QTreeWidgetItem(table_);
    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
    it->setCheckState(0, p.pinned ? Qt::Checked : Qt::Unchecked);
    it->setData(0, Qt::UserRole, name);
    it->setData(0, Qt::UserRole + 1, p.r.ch.hdzero);
    if (p.pinned) it->setIcon(0, pinIcon(p.r.ch.hdzero ? kHdzColour : kAnalogColour));
    it->setToolTip(0, p.pinned ? tr("Pinned: untick to let the advice choose this pilot's channel again.")
                               : tr("Tick to pin this channel (it is already given to a pilot)."));
    it->setText(1, p.r.ch.hdzero ? QStringLiteral("HDZero") : tr("Analog"));
    it->setText(2, name);
    if (p.pinned) {
        QFont bold = table_->font();
        bold.setBold(true);
        it->setFont(2, bold);
    }
    it->setText(3, QString::number(p.r.ch.mhz, 'f', 0));
    if (p.pinned && !heatId_.isEmpty()) {  // lo pone la manga: sin casilla, y con su piloto
        it->setData(0, Qt::CheckStateRole, QVariant());
        it->setToolTip(0, QString());
        for (const Pin &pin : pinned_)
            if (pin.name == name && pin.hdzero == p.r.ch.hdzero)
                if (const heats::Pilot *who = heats::pilot(roster_, pin.pilot))
                    it->setText(2, name + QStringLiteral(" · ") + who->name);
    }
    return it;
}

void ChannelAnalyzer::showUnmeasured(const advisor::Advice &a) {
    QString s = session_.running() ? tr("Waiting for the first sweep...")
                                   : tr("Choose the bands and how many pilots will fly, then start the analysis.");
    if (!pinned_.isEmpty()) {
        const QString pins = pinnedLabels().join(QStringLiteral(", "));
        s += QStringLiteral(" ") + (heatId_.isEmpty() ? tr("Pinned: %1.").arg(pins)
                                                      : heatName().toHtmlEscaped() + QStringLiteral(": ") + pins);
    }
    showAnswer({session_.running() ? tr("Measuring...") : tr("Not measured yet"), s, Card::Tone::Neutral});
    for (size_t i = 0; i < a.picks.size(); i++) {
        addPickSection(a.picks, i);
        QTreeWidgetItem *it = addPickRow(a.picks[i]);
        it->setText(4, QStringLiteral("-"));
        it->setText(5, QStringLiteral("-"));
        it->setText(6, session_.running() ? tr("not measured yet") : tr("not measured yet: start the analysis"));
    }
    for (int c = 0; c < 6; c++) table_->resizeColumnToContents(c);
}

void ChannelAnalyzer::addAdviceRow(const advisor::Pick &p, const std::vector<advisor::Wifi> &wifi,
                                   const QStringList &mineHere) {
    QTreeWidgetItem *it = addPickRow(p);
    it->setText(4, QStringLiteral("%1 dB").arg(p.r.noise_db, 0, 'f', 1));
    it->setText(5, QStringLiteral("%1 %").arg(qRound(p.r.burst * 100)));
    QStringList note;
    if (const QString n = noteText(p, wifi); !n.isEmpty()) note << n;
    if (p.pinned)
        // se da por mio sin preguntar (los fijados se guardan: otro dia puede ser otro piloto): que se vea
        for (const Pilot &pl : last_.pilots)
            if (onAir(pl) && onPinned({p.r.ch}, pl)) {
                note << tr("%1 is on the air here: taken as yours (if it is not, unpin this channel)")
                            .arg(pilotShown(pl));
                break;
            }
    if (const QString to = better_.value(pinKey(QString::fromStdString(p.r.ch.name), p.r.ch.hdzero));
        p.pinned && !to.isEmpty())
        note << tr("better on %1").arg(to);
    for (const QString &m : mineHere) note << tr("your pilot %1 is already here").arg(m);
    it->setText(6, note.join(QStringLiteral("; ")));
    it->setForeground(4, ratingColour(p.r));
}

ChannelAnalyzer::Answer ChannelAnalyzer::answerFor(const advisor::Advice &a, const QStringList &toMove) const {
    QStringList names;
    for (const auto &p : a.picks)
        if (!p.pinned) names << pinLabel(QString::fromStdString(p.r.ch.name), p.r.ch.hdzero);
    const QStringList pinnedNames = pinnedLabels();
    // el aviso de interferencia, por los que elige la recomendacion (lo de los fijados ya se ve en la tabla)
    float worstSuggested = 0;
    for (const auto &p : a.picks)
        if (!p.pinned) worstSuggested = std::max(worstSuggested, p.r.noise_db);
    Answer out;
    QString &s = out.headline;
    QStringList details;  // sin color: el de la tarjeta (un aviso amarillo sobre fondo amarillo no se lee)
    if (a.picks.empty()) s = tr("Set how many pilots will fly.");
    else if (!heatId_.isEmpty() && !pinnedNames.isEmpty()) {
        s = heatName().toHtmlEscaped() + QStringLiteral(": ") + pinnedNames.join(QStringLiteral(", ")) + QLatin1Char('.');
        if (!names.isEmpty()) s += QLatin1Char(' ') + tr("For more pilots: %1.").arg(names.join(QStringLiteral(", ")));
    } else if (pinnedNames.isEmpty()) s = tr("Recommended: %1.").arg(names.join(QStringLiteral(", ")));
    else if (names.isEmpty()) s = tr("Pinned: %1.").arg(pinnedNames.join(QStringLiteral(", ")));
    else s = tr("Pinned: %1. Suggested for the rest: %2.").arg(pinnedNames.join(QStringLiteral(", ")),
                                                                  names.join(QStringLiteral(", ")));
    const bool move = !toMove.isEmpty() && !a.picks.empty();
    const std::optional<double> rise = floor_.rise();
    if (!a.complete) out.tone = Card::Tone::Bad;
    else if (worstSuggested >= 8 || move || rise || !last_.clippedMHz.isEmpty()) out.tone = Card::Tone::Warn;
    if (!a.complete)
        details << (pinnedNames.isEmpty()
                        ? tr("Not enough room for that many pilots in these bands with safe spacing: add "
                             "bands or fly fewer at once.")
                        : tr("Not enough room for that many pilots with safe spacing next to the pinned "
                             "channels: unpin some, add bands or fly fewer at once."));
    else if (worstSuggested >= 8)
        details << tr("Even the best channels have noticeable interference here.");
    QStringList better;
    for (const Pin &p : pinned_)
        if (const QString to = better_.value(pinKey(p.name, p.hdzero)); !to.isEmpty())
            better << QStringLiteral("<b>%1 → %2</b>").arg(pinText(p).toHtmlEscaped(), to);
    if (!better.isEmpty()) {
        details << tr("Better on another channel: %1.").arg(better.join(QStringLiteral(", ")));
        if (out.tone == Card::Tone::Accent) out.tone = Card::Tone::Warn;
    }
    // los nombres de red son de cualquiera: texto, no HTML (details va en un QLabel con texto enriquecido)
    if (!a.wifi.empty())
        details << tr("WiFi seen on channel(s) %1: it counts against the channels it covers, "
                      "even while quiet.")
                       .arg(wifiChannels(a.wifi, QStringLiteral("\u2013")).join(QStringLiteral(", ")).toHtmlEscaped());
    if (move) {
        QStringList bold;
        for (const QString &m : toMove) bold << QStringLiteral("<b>%1</b>").arg(m);
        details << (toMove.size() == 1
                        ? tr("%1 must change to one of the suggested channels (or pin its channel if it stays).")
                        : tr("%1 must change to the suggested channels (or pin their channels if they stay)."))
                       .arg(bold.join(QStringLiteral(", ")));
    }
    details << saturationNotes(rise);
    if (last_.sweeps < 3) details << tr("(still learning: let it run a few sweeps)");
    out.details = details.join(QLatin1Char(' '));
    return out;
}

// receptor saturado (src/saturation.h): el suelo de toda la banda ha subido o un paso recorta
QStringList ChannelAnalyzer::saturationNotes(std::optional<double> rise) const {
    QStringList out;
    if (rise)
        out << tr("The noise floor has risen %1 dB since the start: is a radio transmitting at high power close to "
                  "the adapter (ELRS, Crossfire)? Move it away or lower its power; meanwhile every channel reads "
                  "noisier.")
                   .arg(*rise, 0, 'f', 0);
    if (!last_.clippedMHz.isEmpty()) {
        QStringList mhz;
        for (double f : last_.clippedMHz) mhz << QString::number(f, 'f', 0);
        out << tr("Very strong signal near %1 MHz: the adapter lowered its gain there (a VTX right next to it?). "
                  "Weak signals there may not show.")
                   .arg(mhz.join(QStringLiteral(", ")));
    }
    return out;
}

QStringList ChannelAnalyzer::wifiChannels(const std::vector<advisor::Wifi> &wifi, const QString &dash) const {
    QStringList chs;
    for (const auto &g : advisor::group_wifi(wifi)) {
        QString c = g.first == g.last ? QString::number(g.first)
                                      : QString::number(g.first) + dash + QString::number(g.last);
        if (const QString n = groupNames(wifiScan_, g); !n.isEmpty()) c += QStringLiteral(" (%1)").arg(n);
        chs << c;
    }
    return chs;
}

void ChannelAnalyzer::setWifiScanner(WifiScanner *s) {
    wifiScan_ = s;
    view_->setWifiNames(s);
    connect(s, &WifiScanner::changed, view_, qOverload<>(&QWidget::update));
    s->follow(this);
}

void ChannelAnalyzer::logAdvice(const advisor::Advice &a, const QStringList &moving) {
    // al log, cuando cambia lo recomendado (canales, notas, WiFi, quien tiene que cambiar), no en cada barrido: los
    // dB van en la linea pero no cuentan como cambio
    if (!session_.running() || last_.sweeps < 3 || a.picks.empty()) return;
    QStringList key, line;
    for (const auto &p : a.picks) {
        const QString name = chName(p.r.ch);
        const QString note = noteText(p, a.wifi);
        // la clave, con lo que se recomienda y no con su texto: el de una red WiFi cambia casi en cada barrido
        // ("ahora callada" / "vista hace poco" / "en uso") sin que cambie nada de lo recomendado
        QString k = name + (p.pinned ? QStringLiteral("*") : QString());
        for (auto n : p.notes) k += QLatin1Char('n') + QString::number(static_cast<int>(n));
        if (p.r.busy >= 0) k += QStringLiteral("b");
        if (p.r.burst > 0.1f) k += QStringLiteral("r");
        if (p.r.wifi >= 0 && p.r.wifi < static_cast<int>(a.wifi.size()))
            k += QStringLiteral("w%1%2").arg(a.wifi[p.r.wifi].ch).arg(p.r.wifi_block ? "B" : "");
        key << k;
        line << QStringLiteral("%1 %2 MHz%3: %4 dB, rafagas %5 %%6")
                    .arg(name)
                    .arg(p.r.ch.mhz, 0, 'f', 0)
                    .arg(p.pinned ? QStringLiteral(" (fijado)") : QString())
                    .arg(p.r.noise_db, 0, 'f', 1)
                    .arg(qRound(p.r.burst * 100))
                    .arg(note.isEmpty() ? QString() : QStringLiteral(" (") + note + QLatin1Char(')'));
    }
    const QStringList wifiChs = wifiChannels(a.wifi, QStringLiteral("-"));
    key << wifiChs.join(QLatin1Char(',')) << moving.join(QLatin1Char(',')) << (a.complete ? "1" : "0");
    const QString k = key.join(QLatin1Char(';'));
    if (k == adviceLogKey_) return;
    adviceLogKey_ = k;
    QString msg = line.join(QStringLiteral("; "));
    if (!wifiChs.isEmpty()) msg += QStringLiteral(" | WiFi: ") + wifiChs.join(QStringLiteral(", "));
    if (!moving.isEmpty()) msg += QStringLiteral(" | tienen que cambiar: ") + moving.join(QStringLiteral(", "));
    if (!a.complete) msg += QStringLiteral(" | no caben con separacion segura");
    KP_LOGI("analizador: recomendacion (barrido %d): %s", last_.sweeps, qUtf8Printable(msg));
}

// ---- canales fijados ----------------------------------------------------------------------------------------

QVector<ChannelAnalyzer::Pin> ChannelAnalyzer::parsePins(const QStringList &list) const {
    // se comprueban contra todas las bandas: un fijado sigue valiendo aunque su banda no se analice
    const auto analog = advisor::analog_channels(kBands), hdz = advisor::hdzero_channels(kBands);
    QVector<Pin> out;
    for (QString t : list) {
        t = t.trimmed();
        Pin p;
        p.pilot = t.section(QLatin1Char('|'), 1).trimmed();
        t = t.section(QLatin1Char('|'), 0, 0);
        p.hdzero = t.startsWith(QLatin1String("hdz:"), Qt::CaseInsensitive);
        p.name = (p.hdzero ? t.mid(4) : t).trimmed().toUpper();
        bool ok = false;
        for (const auto &c : p.hdzero ? hdz : analog) ok = ok || QString::fromStdString(c.name) == p.name;
        bool dup = false;
        for (const Pin &q : out) dup = dup || (q.name == p.name && q.hdzero == p.hdzero);
        if (ok && !dup) out.push_back(p);
    }
    return out;
}

std::vector<advisor::Candidate> ChannelAnalyzer::pinnedCandidates() const {
    // los mismos Candidate que advise y el seguimiento (mismo ancho: HDZero estrecho); fuera de las bandas
    // elegidas, el de la lista de todas
    const std::string b = bands().toStdString();
    const bool narrow = narrow_ && narrow_->isChecked();
    const auto analog = advisor::analog_channels(b), hdz = advisor::hdzero_channels(b, narrow);
    const auto analogAll = advisor::analog_channels(kBands), hdzAll = advisor::hdzero_channels(kBands, narrow);
    std::vector<advisor::Candidate> out;
    for (const Pin &p : pinned_) {
        const std::string n = p.name.toStdString();
        const advisor::Candidate *found = nullptr;
        for (const auto *list : {p.hdzero ? &hdz : &analog, p.hdzero ? &hdzAll : &analogAll})
            for (const auto &c : *list)
                if (!found && c.name == n) found = &c;
        if (found) out.push_back(*found);  // siempre (parsePins): pinned_ y race_.health() van a la par
    }
    return out;
}

QString ChannelAnalyzer::pinsText() const {
    QStringList l;
    for (const Pin &p : pinned_) l << pinText(p);
    return l.join(QStringLiteral(", "));
}

bool ChannelAnalyzer::isPinned(const QString &name, bool hdzero) const {
    for (const Pin &p : pinned_)
        if (p.name == name && p.hdzero == hdzero) return true;
    return false;
}

void ChannelAnalyzer::savePins() const {
    QStringList l;
    for (const Pin &p : pinned_)
        l << (p.hdzero ? QStringLiteral("hdz:") : QString()) + p.name +
                 (p.pilot.isEmpty() ? QString() : QLatin1Char('|') + p.pilot);
    appSettings().setValue("analyzer/pinned", l);
    appSettings().setValue("analyzer/heat", heatId_);
}

void ChannelAnalyzer::setPins(const QVector<Pin> &pins, const QString &heat) {
    pinned_ = pins;
    heatId_ = heat;
    if (heat_) {
        const QSignalBlocker block(heat_);  // solo lo muestra
        heat_->setCurrentIndex(std::max(0, heat_->findData(heatId_)));
    }
    applyHeatCounts();
    savePins();
    followRotorHazard(heatId_ == kRotorHazardHeat);  // otra manga, o fijados a mano: deja de seguirle
    moves_.clear();
    auto_.pinsChanged();  // otros fijados: lo de cada uno vuelve a empezar
    noBetter_.clear();
    // cambio a mano: el seguimiento vuelve a empezar (sin fijados, se apaga); parado, lo de la ultima carrera ya
    // no casa con los fijados
    if (auto_.running() && !pinned_.isEmpty()) {
        // otros pilotos: lo de hasta ahora se cierra con su resumen y sigue como otra carrera
        addSummary();
        endRaceRec();
        race_.start(pinnedCandidates());
        beginRaceRec();
        updateShots();
        addEvent(Ev::Start, QString(), tr("Pinned channels changed by hand"),
                 tr("Tracking starts again with %1.").arg(pinsText()));
    } else if (auto_.running()) setRace(false, tr("No pinned channels left"));
    else race_.start({});
    if (pinned_.isEmpty()) setArmed(false);
    updateAir();
    recompute();
    updateRace();
}

void ChannelAnalyzer::togglePin(const QString &name, bool hdzero) {
    QVector<Pin> pins = pinned_;
    bool removed = false;
    for (int i = pins.size() - 1; i >= 0; i--)
        if (pins[i].name == name && pins[i].hdzero == hdzero) {
            pins.removeAt(i);
            removed = true;
        }
    if (!removed) pins.push_back(Pin{name, hdzero});
    setPins(pins);
}

bool ChannelAnalyzer::pinnedMine(const Pilot &p) const { return onPinned(pinnedCandidates(), p); }

// ---- mangas guardadas ---------------------------------------------------------------------------------------

void ChannelAnalyzer::reloadHeats() {
    roster_ = heats::load(appSettings());
    const bool rh = rh_ && !rotorhazard::baseUrl(appSettings().value(rotorhazard::kSettingsKey).toString()).isEmpty();
    if (heatId_ == kRotorHazardHeat ? !rh : !heats::heat(roster_, heatId_)) heatId_.clear();  // borrada
    {
        const QSignalBlocker block(heat_);
        heat_->clear();
        heat_->addItem(tr("Analysis mode"), QString());
        for (const heats::Heat &h : roster_.heats) heat_->addItem(h.name, h.id);
        if (rh) heat_->addItem(QStringLiteral("RotorHazard"), kRotorHazardHeat);
        heat_->setCurrentIndex(std::max(0, heat_->findData(heatId_)));
    }
    applyHeatCounts();
    followRotorHazard(heatId_ == kRotorHazardHeat);
}

QString ChannelAnalyzer::heatName() const {
    if (heatId_ == kRotorHazardHeat) return rhHeat_.isEmpty() ? QStringLiteral("RotorHazard") : rhHeat_;
    const heats::Heat *h = heats::heat(roster_, heatId_);
    return h ? h->name : QString();
}

void ChannelAnalyzer::applyHeatCounts() {
    int analog = appSettings().value("analyzer/analog", 4).toInt(), hdz = appSettings().value("analyzer/hdzero", 0).toInt();
    if (!heatId_.isEmpty() && !pinned_.isEmpty()) {  // vacia (RotorHazard aun no ha contestado): los de a mano
        hdz = int(std::count_if(pinned_.cbegin(), pinned_.cend(), [](const Pin &p) { return p.hdzero; }));
        analog = int(pinned_.size()) - hdz;
    }
    const QSignalBlocker a(nAnalog_), h(nHdz_);  // quien llama recalcula
    nAnalog_->setValue(analog);
    nHdz_->setValue(hdz);
}

void ChannelAnalyzer::editHeats() {
    // sin exec(): en la web (Qt wasm, un solo hilo) no se puede bloquear y la app se para. Lo aceptado, al cerrarla
    const bool damaged = isDamaged(appSettings(), heats::kSettingsKey) || isDamaged(appSettings(), pilotlog::kSettingsKey);
    auto *d = new HeatsDialog(roster_, pilotlog::load(appSettings()), this);
    if (damaged)
        d->setNotice(tr("The saved pilots and heats, or their history, could not be read. A copy is kept in the "
                        "settings file: %1").arg(appSettings().fileName()));
    d->setRotorHazard(appSettings().value(rotorhazard::kSettingsKey).toString());
    d->setAttribute(Qt::WA_DeleteOnClose);
    connect(d, &QDialog::accepted, this, [this, d] { heatsEdited(d->roster(), d->rotorHazard()); });
    d->open();
}

void ChannelAnalyzer::heatsEdited(const heats::Roster &r, const QString &rotorHazard) {
    heats::save(appSettings(), r);
    if (rotorHazard.isEmpty()) appSettings().remove(rotorhazard::kSettingsKey);
    else appSettings().setValue(rotorhazard::kSettingsKey, rotorHazard);
    reloadHeats();
    // la manga elegida, como haya quedado; en carrera no se cambian los fijados (volveria a empezar): solo los nombres
    if (!auto_.running() && !heatId_.isEmpty()) chooseHeat(heatId_);
    else updateRace();
}

void ChannelAnalyzer::chooseHeat(const QString &id) {
    if (id == kRotorHazardHeat) {  // sus canales llegan con su respuesta: hasta entonces, los mismos
        setPins(pinned_, id);
        return;
    }
    QVector<Pin> pins;
    if (const heats::Heat *h = heats::heat(roster_, id)) {
        for (const heats::Slot &s : h->lineup)
            for (Pin p : parsePins({heats::pinOf(s)})) {
                p.pilot = s.pilotId;
                pins.push_back(p);
            }
    } else {
        pins = pinned_;  // sin manga: los mismos canales, sin nombres
        for (Pin &p : pins) p.pilot.clear();
    }
    setPins(pins, heats::heat(roster_, id) ? id : QString());
}

void ChannelAnalyzer::followRotorHazard(bool on) {
    showHeatState();
#ifndef Q_OS_WASM
    auto *rh = static_cast<rotorhazard::Link *>(rh_);
    if (!rh) return;
    const QString typed = appSettings().value(rotorhazard::kSettingsKey).toString();
    const QString base = on ? rotorhazard::baseUrl(typed) : QString();
    if (base == rh->base()) return;
    rh->setBase(base);
    rhStatus_.reset();  // otra direccion, o ya no se le sigue: lo que dijo ya no cuenta
    if (!base.isEmpty()) 
        showRotorHazard(QString(), LinkState::Testing, tr("Connecting..."), tr("Connecting to %1...").arg(base));
#else
    (void)on;
#endif
}

void ChannelAnalyzer::showRotorHazard(const QString &heat, LinkState s, const QString &state, const QString &tip) {
    heatDot_->setStyleSheet(dotStyle(s));
    heatState_->setText(state);
    for (QLabel *l : {heatDot_, heatState_}) l->setToolTip(tip);
    const int i = heat_->findData(kRotorHazardHeat);
    if (i < 0) return;
    heat_->setItemText(i, heat.isEmpty() ? QStringLiteral("RotorHazard") : tr("RotorHazard · %1").arg(heat));
    heat_->setItemData(i, tip, Qt::ToolTipRole);
}

void ChannelAnalyzer::rotorHazardReplied(const rotorhazard::Reply &r) {
    if (heatId_ != kRotorHazardHeat) return;
    if (r.problem != rotorhazard::Problem::None) {
        showRotorHazard(QString(), LinkState::Failed,
                        r.problem == rotorhazard::Problem::OtherFormat ? tr("Different version") : tr("No plugin"),
                        rotorhazard::problemText(r));
        return;
    }
    const rotorhazard::State &s = r.state;
    rhHeat_ = s.heatId ? s.heatName : QString();
    // su manga: sus canales con sus pilotos (los que no estaban, dados de alta); en practica, las frecuencias de sus
    // nodos, sin piloto. En carrera no se cambian (volveria a empezar)
    heats::Roster roster = roster_;
    const rotorhazard::Lineup line = rotorhazard::lineupOf(roster, s, advisor::analog_channels(kBands));
    if (roster.pilots.size() != roster_.pilots.size()) {
        roster_ = roster;
        heats::save(appSettings(), roster_);
    }
    QVector<Pin> pins;
    for (const heats::Slot &sl : line.lineup)
        for (Pin p : parsePins({heats::pinOf(sl)})) {
            p.pilot = sl.pilotId;
            pins.push_back(p);
        }
    const auto same = [](const Pin &a, const Pin &b) {
        return a.name == b.name && a.hdzero == b.hdzero && a.pilot == b.pilot;
    };
    const bool changed = !std::equal(pins.cbegin(), pins.cend(), pinned_.cbegin(), pinned_.cend(), same);
    if (changed && !auto_.running()) setPins(pins, kRotorHazardHeat);
    QString tip = s.heatId ? tr("Following heat %1 of RotorHazard.").arg(rhHeat_)
                           : tr("RotorHazard is in practice mode: the frequencies of its nodes are pinned.");
    if (!line.skipped.isEmpty())
        tip += QLatin1Char(' ') + tr("Not pinned (switched off, outside the bands or on another pilot's channel): %1.")
                                      .arg(line.skipped.join(QStringLiteral(", ")));
    showRotorHazard(s.heatId ? rhHeat_ : tr("practice"), LinkState::Connected, tr("Connected"), tip);
    // su carrera, la de aqui
    const rotorhazard::RaceCmd cmd = rotorhazard::raceCommand(rhStatus_.value_or(rotorhazard::Status::Ready), s.status);
    rhStatus_ = s.status;
    if (cmd == rotorhazard::RaceCmd::Start && !auto_.running()) setRace(true, tr("Started by RotorHazard"));
    else if (cmd == rotorhazard::RaceCmd::Stop && auto_.running()) setRace(false, tr("Stopped by RotorHazard"));
}

void ChannelAnalyzer::rotorHazardLost(const QString &why) {
    if (heatId_ != kRotorHazardHeat) return;
    // la carrera sigue: se para con la siguiente respuesta (o a mano)
    showRotorHazard(QString(), LinkState::Failed, tr("No answer"), rotorhazard::noAnswerText(why));
}

QString ChannelAnalyzer::pinText(const Pin &p) const {
    const heats::Pilot *who = heats::pilot(roster_, p.pilot);
    return p.name + (p.hdzero ? QStringLiteral(" HDZero") : QString()) +
           (who ? QStringLiteral(" · ") + who->name : QString());
}

QString ChannelAnalyzer::raceLabel(int i) const {
    const advisor::Candidate &c = race_.health()[size_t(i)].ch;
    // el fijado i es el de la carrera mientras no se fije otro a mano (entonces la carrera vuelve a empezar)
    const bool same = i < pinned_.size() && pinned_[i].name.toStdString() == c.name && pinned_[i].hdzero == c.hdzero;
    return same ? pinText(pinned_[i]) : chName(c);
}

// ---- seguimiento de carrera ---------------------------------------------------------------------------------

void ChannelAnalyzer::setRace(bool on, const QString &why) {
    on = on && session_.running() && !pinned_.isEmpty();
    if (on != auto_.running()) {
        if (on) auto_.start(surveyT_);  // empezada (a mano o sola): ya no se espera a nadie
        else auto_.stop();
        pendingShots_.clear();
        moves_.clear();
        raceLogKeys_.clear();
        noBetter_.clear();
        const QString pins = pinsText();
        const QString how = why.isEmpty() ? tr("By hand") : why;
        if (on) {
            race_.start(pinnedCandidates());  // apagado: lo apuntado se queda a la vista
            beginRaceRec();
            KP_LOGI("carrera: seguimiento en marcha (%s; fijados: %s)", qUtf8Printable(how),
                    qUtf8Printable(pins));
            addEvent(Ev::Start, QString(), tr("Race started"),
                     tr("%1. Pinned: %2.").arg(how, pins));
        } else {
            KP_LOGI("carrera: seguimiento parado tras %d barrido(s) (%s)", race_.sweeps(), qUtf8Printable(how));
            addSummary();
            nextRaceMoves();
            addEvent(Ev::Info, QString(), tr("Race stopped"),
                     tr("%1, after %n sweep(s).", nullptr, race_.sweeps()).arg(how));
            endRaceRec();  // se guarda automaticamente, si se ha pedido
        }
        updateShots();
        updateAir();
        recompute();
    }
    updateRace();
}

void ChannelAnalyzer::updateShots() {
    // solo los pilotos analogicos fijados, cada uno en su canal (a menos de race::kMatchMhz, como el seguimiento):
    // solo sus pasos alargan la captura y solo ellos se decodifican otra vez
    QVector<QPair<double, double>> bands;
    if (auto_.running())
        for (const auto &h : race_.health())
            if (!h.ch.hdzero) bands.push_back({h.ch.mhz - race::kMatchMhz, h.ch.mhz + race::kMatchMhz});
    link_->setShots(bands);
}

void ChannelAnalyzer::updateRaceControls() {
    // aqui pasa cada cambio de la carrera (el boton lo muestra): el aviso, solo si cambia
    if (const bool racing = auto_.running() || auto_.armed(); racing != racing_) {
        racing_ = racing;
        emit racingChanged(racing);
    }
    unpinBtn_->setEnabled(!pinned_.isEmpty());
    updateClearButton();  // en carrera, no
    raceNotice_->setVisible(auto_.running());
    // el punto rojo de "grabando"
    raceNotice_->setText(QStringLiteral("<span style=\"color:%1\">\u25CF</span> %2")
                             .arg(kAlertColour.name(), tr("Race in progress").toHtmlEscaped()));
    raceNotice_->setToolTip(tr("Following the pinned channels %1. Click to see the race.").arg(pinsText()));
    // el boton: parar (la carrera o la espera) siempre se puede; empezar ya, con el analisis en marcha y fijados;
    // al salir los pilotos, ademas si el analisis puede arrancar (lo arranca: hace falta adaptador)
    const bool whenUp = startWhenUp_->isChecked();
    const bool canStart = session_.running() || (whenUp && session_.adapterOpen() && haveChannels());
    raceBtn_->setEnabled(auto_.running() || auto_.armed() || (!pinned_.isEmpty() && canStart));
    raceBtn_->setAction(auto_.running() || auto_.armed() ? ActionButton::Action::Stop : ActionButton::Action::Start);
    const QString now = tr("Start race"), up = tr("Start when the pilots are up"), wait = tr("Stop waiting"),
                  stop = tr("Stop race");
    raceBtn_->reserveWidthFor({now, up, wait, stop});
    raceBtn_->setText(auto_.running() ? stop : auto_.armed() ? wait : whenUp ? up : now);
    raceBtn_->setToolTip((whenUp ? startWhenUp_ : startNow_)->toolTip());
    // como empieza no cambia a media carrera ni esperando; parar sola, si
    startNow_->setEnabled(!auto_.running() && !auto_.armed());
    startWhenUp_->setEnabled(!auto_.running() && !auto_.armed());
    armLbl_->setVisible(whenUp);
    armCount_->setVisible(whenUp);
    {
        // "todos" sigue siendo todos con mas o menos fijados; un numero se queda (o, mientras haya menos fijados,
        // baja al maximo y luego vuelve: es lo que se eligio)
        const QSignalBlocker b(armCount_);
        armCount_->setMaximum(std::max(1, static_cast<int>(pinned_.size())));
        armCount_->setValue(armWanted_ == 0 ? armCount_->maximum() : std::min(armWanted_, armCount_->maximum()));
        auto *sb = static_cast<AllSpinBox *>(armCount_);
        sb->setAllText(sb->allText);  // al cambiar el maximo, el mismo valor puede pasar a ser "todos"
    }
}

std::vector<advisor::Signal> ChannelAnalyzer::raceSignals() const {
    // visto hace menos de kRaceHoldS: los pilotos se miden menos a menudo que el espectro. Su SNR cuenta si se midio
    // desde el barrido anterior: el seguimiento va al acabar el barrido y el piloto se mide en su paso, segundos
    // antes. Medido con el adaptador (2026-12-03): con "en el ultimo segundo" (ageS == 0), "SNR 0 / 0 dB" toda la
    // carrera con R1 medido a 53, 47, 21 y 39 dB
    const double since = raceFedT_ < 0 ? kRaceHoldS : session_.now() - raceFedT_;
    std::vector<advisor::Signal> now;
    for (const Pilot &p : last_.pilots)
        if (p.ageS < kRaceHoldS) {
            advisor::Signal s = toSignal(p);
            s.fresh = p.ageS == 0 || p.ageS < since;
            now.push_back(s);
        }
    return now;
}

// ---- auto-inicio y fin automatico --------------------------------------------------------------------------

void ChannelAnalyzer::setArmed(bool on) {
    on = on && !pinned_.isEmpty() && !auto_.running();
    if (on && !session_.running()) {
        if (session_.adapterOpen() && haveChannels()) toggle();  // arranca el analisis: sin barridos no se ve a nadie
        on = session_.running();
    }
    if (on != auto_.armed()) {
        if (on) auto_.arm();
        else auto_.disarm();
        const int n = static_cast<int>(pinned_.size());
        const int want = armWant();
        if (on) KP_LOGI("carrera: esperando a %d de %d piloto(s) para empezar", want, n);
        else KP_LOGI("carrera: ya no se espera a los pilotos");
        if (on && session_.running() && last_.sweeps > 0) checkArmed(raceSignals());  // ya pueden estar todos
    }
    updateRace();
}

int ChannelAnalyzer::armWant() const {
    const int n = static_cast<int>(pinned_.size());
    return armWanted_ == 0 ? n : std::min(armWanted_, n);
}

void ChannelAnalyzer::checkArmed(const std::vector<advisor::Signal> &now) {
    if (auto_.waiting(pinnedCandidates(), now, armWant()))
        setRace(true, tr("Started by itself: %1 of %2 pilot(s) on their channels")
                          .arg(auto_.present())
                          .arg(pinned_.size()));
}

void ChannelAnalyzer::checkLanded(const std::vector<advisor::Signal> &now) {
    const std::vector<advisor::Candidate> pinned = pinnedCandidates();
    const race::AutoRun::Flight f = auto_.flying(pinned, now, surveyT_, autoStop_->isChecked());
    if (!f.lingering.empty()) {
        // los demas han aterrizado y estos siguen: no parara sola mientras sigan (puede ser un VTX ajeno)
        QStringList still;
        for (int i : f.lingering) still << chName(pinned[size_t(i)]);
        const QString l = still.join(QStringLiteral(", "));
        KP_LOGI("carrera: solo queda en el aire %s; no para sola mientras siga", qUtf8Printable(l));
        addEvent(Ev::Warn, l, tr("Still on the air: the race will not stop by itself"),
                 tr("The other pilots are no longer seen. If this is not one of your pilots (someone else's VTX "
                    "near its channel), stop the race by hand."),
                 still.size() == 1 ? f.lingering.front() : -1);
    }
    if (f.stop) setRace(false, tr("Stopped by itself: no pilot on the air for over a minute"));
}

// ---- historial (src/race_history.h) --------------------------------------------------------------------------

void ChannelAnalyzer::addEvent(Ev kind, const QString &channel, const QString &what, const QString &detail,
                               int pilot, const QString &stats, const QString &to) {
    history_->addEvent(kind, race_.sweeps(), channel, what, detail, pilot, stats, to);
}

void ChannelAnalyzer::beginRaceRec() {
    QStringList channels;
    QVector<RaceHistory::Who> who;
    for (const auto &h : race_.health()) channels << chName(h.ch);
    for (const Pin &p : pinned_) {  // en el orden de race_.health() (pinnedCandidates)
        const heats::Pilot *named = heats::pilot(roster_, p.pilot);
        who.push_back({p.pilot, named ? named->name : QString()});
    }
    history_->beginRace(race_.health(), channels, who);
    const heats::Heat *h = heats::heat(roster_, heatId_);
    raceHeat_ = heatId_ == kRotorHazardHeat ? rhHeat_ : h ? h->name : QString();
    evidence_.start(race_.health().size());
    pendingShots_.clear();  // las que no se llegaron a usar son de la carrera anterior
}

void ChannelAnalyzer::endRaceRec() {
    history_->raceEnded();
    if (history_->races().isEmpty()) return;
    const QVector<pilotlog::Entry> lines = pilotlog::entriesOf(history_->races().back(), history_->events(), raceHeat_);
    if (lines.isEmpty()) return;  // nadie con nombre, o nadie en el aire
    pilotlog::Log log = pilotlog::load(appSettings());
    log.add(lines);
    pilotlog::save(appSettings(), log);
}

void ChannelAnalyzer::keepShots(const QVector<PilotShot> &shots) {
    for (const PilotShot &s : shots) {
        auto it = std::find_if(pendingShots_.begin(), pendingShots_.end(),
                               [&](const PilotShot &p) { return std::abs(p.freqMHz - s.freqMHz) < race::kMatchMhz; });
        if (it == pendingShots_.end()) pendingShots_.push_back(s);
        else *it = s;
    }
}

// en el log, cada barrido con una senal ajena encima de un fijado: cual (para ver si es otro VTX de verdad o el mismo
// visto dos veces; el informe solo lo dice en las imagenes)
void ChannelAnalyzer::logIntruders() const {
    for (const race::ChannelHealth &h : race_.health())
        if (h.now_intruder)
            KP_LOGI("carrera: %s: senal ajena en su canal: %s %.1f MHz, ancho %.1f MHz, SNR %.0f dB",
                    qUtf8Printable(chName(h.ch)), qUtf8Printable(intruderKind(*h.now_intruder)),
                    h.now_intruder->mhz, h.now_intruder->bw_mhz, double(h.now_intruder->snr_db));
}

void ChannelAnalyzer::feedEvidence() {
    const auto &hs = race_.health();
    for (int i = 0; i < static_cast<int>(hs.size()); i++) {
        const race::ChannelHealth &h = hs[i];
        // la de su piloto: la mas cercana a su canal (como race::Monitor, a menos de kMatchMhz); HDZero no tiene
        const PilotShot *shot = nullptr;
        for (const PilotShot &s : pendingShots_)
            if (!h.ch.hdzero && std::abs(s.freqMHz - h.ch.mhz) < race::kMatchMhz &&
                (!shot || std::abs(s.freqMHz - h.ch.mhz) < std::abs(shot->freqMHz - h.ch.mhz)))
                shot = &s;
        const bool wasOpen = evidence_.open(i);
        const int ep = evidence_.sweep(i, h.now, h.now_db, shot != nullptr);
        // de cuando a cuando (el informe): empieza al empeorar y acaba al recuperarse
        const int last = evidence_.episodes(i) - 1;
        if (!wasOpen && evidence_.open(i)) history_->episodeStarted(i, last);
        if (wasOpen && !evidence_.open(i)) history_->episodeEnded(i, last);
        if (ep < 0) continue;
        // flojo con buena SNR: es que alguien mas emite encima (race::look); y cual es, para saber si es otro de
        // verdad o el mismo VTX visto dos veces
        const bool intruder = h.now == race::Look::Bad && shot->snrDb >= race::kLowSnrDb;
        const QString snr = tr("SNR %1 dB").arg(shot->snrDb, 0, 'f', 0);
        QString detail = snr;
        if (intruder) {
            detail += QStringLiteral(" · ") + tr("someone else on its channel");
            if (h.now_intruder) detail += QStringLiteral(" (%1, %2 MHz)").arg(intruderKind(*h.now_intruder))
                                              .arg(h.now_intruder->mhz, 0, 'f', 0);
        }
        history_->addShot(i, ep, race_.sweeps(), chName(h.ch), shot->image, detail);
    }
    pendingShots_.clear();
}

void ChannelAnalyzer::addSummary() {
    const auto &hs = race_.health();
    if (race_.sweeps() == 0) return;
    history_->syncHealth(hs);
    const int worst = race_.worst();
    for (int i = 0; i < static_cast<int>(hs.size()); i++)
        addEvent(Ev::Summary, chName(hs[i].ch),
                 i == worst && hs.size() > 1 ? tr("Summary (worst video)") : tr("Summary"),
                 RaceHistory::healthText(hs[i], true), i);
}

QWidget *ChannelAnalyzer::buildHistoryPage() {
    history_ = new RaceHistory;
    history_->setObjectName(QStringLiteral("history"));
    connect(history_, &RaceHistory::eventsChanged, this, &ChannelAnalyzer::updateHistoryTab);
    connect(history_, &RaceHistory::clearRequested, this, [this] {
        history_->clear(auto_.running());
        evidence_.forgetImages();  // sus imagenes se han ido: la siguiente de un empeoramiento abierto vuelve a valer
    });
    connect(history_, &RaceHistory::windowToggled, this,
            [this] { setHistoryInWindow(!historyWin_ || !historyWin_->isVisible()); });
    historyPage_ = new QStackedWidget;
    historyHost_ = new QWidget;
    auto *hv = new QVBoxLayout(historyHost_);
    hv->setContentsMargins(0, 0, 0, 0);
    hv->addWidget(history_);
    historyPage_->addWidget(historyHost_);
    auto *away = new QWidget;
    auto *av = new QVBoxLayout(away);
    historyElsewhere_ = new QLabel;
    historyElsewhere_->setObjectName(QStringLiteral("historyElsewhere"));
    historyElsewhere_->setWordWrap(true);
    av->addWidget(historyElsewhere_);
    historyBack_ = new QPushButton;
    historyBack_->setObjectName(QStringLiteral("historyBack"));
    connect(historyBack_, &QPushButton::clicked, this, [this] { setHistoryInWindow(false); });
    av->addWidget(historyBack_, 0, Qt::AlignLeft);
    av->addStretch(1);
    historyPage_->addWidget(away);
    return historyPage_;
}

void ChannelAnalyzer::setHistoryInWindow(bool on) {
    if (on && !historyWin_) {
        historyWin_ = new QWidget(this, Qt::Window);  // se cierra con el analizador
        auto *wl = new QVBoxLayout(historyWin_);
        wl->setContentsMargins(0, 0, 0, 0);
        historyWin_->resize(1000, 720);
        historyWin_->installEventFilter(this);
    }
    if (on) {
        historyWin_->layout()->addWidget(history_);
        historyWin_->setWindowTitle(historyTitle());
        historyWin_->show();
        historyWin_->raise();
        historyWin_->activateWindow();
        historyPage_->setCurrentIndex(1);
    } else {
        historyHost_->layout()->addWidget(history_);
        if (historyWin_) historyWin_->hide();
        historyPage_->setCurrentIndex(0);
    }
    history_->show();
    history_->setInWindow(on);
    history_->refreshPilots();
}

QString ChannelAnalyzer::historyTitle() const {
    return tr("Race history") + QStringLiteral(" · ") + QLatin1String(kAppName);
}

bool ChannelAnalyzer::historyShown() const {
    return (tabs_->currentIndex() == 1 && raceViews_->currentIndex() == 1) || (historyWin_ && historyWin_->isVisible());
}

bool ChannelAnalyzer::eventFilter(QObject *o, QEvent *e) {
    for (const Legend &l : legends_) {
        if (o == l.box && e->type() == QEvent::MouseButtonPress) {
            l.button->setChecked(false);
            return true;
        }
        if (o == l.graph && (e->type() == QEvent::Resize || e->type() == QEvent::Move) && l.box->isVisible())
            placeLegend(l);
    }
    if (o == raceNotice_ && e->type() == QEvent::MouseButtonRelease) {
        tabs_->setCurrentIndex(1);
        liveBtn_->setChecked(true);
    }
    if (o == historyWin_ && e->type() == QEvent::Close && history_->window() == historyWin_)
        setHistoryInWindow(false);
    return QWidget::eventFilter(o, e);
}

void ChannelAnalyzer::updateHistoryTab(int events) {
    historyBtn_->setText(events == 0 ? tr("History") : tr("History (%1)").arg(events));
}

void ChannelAnalyzer::rowAdvice(int i, QString &rec, QString &tip, QColor &col, bool &noBetter) const {
    // como va este canal, de un vistazo; parada la carrera, para la siguiente: "-> F3", o por que no se cambia
    const race::ChannelHealth &h = race_.health()[i];
    const QColor red = badColour(), orange = warnColour(), green = goodColour();
    rec.clear();
    tip.clear();
    col = QColor();
    noBetter = false;
    for (const auto &m : moves_) {
        if (m.from != i) continue;
        rec = moveText(m);
        // solo el por que: lo que hay que hacer (Aplicar) lo pone la tabla en su ayuda (addRaceRow); al Historial y
        // al informe no les sirve
        tip = m.cause == race::Cause::Intruder ? tr("Someone else is transmitting on top of it.")
                                               : tr("Interference or WiFi on its channel.");
        col = red;
        return;
    }
    if (h.seen == 0 || h.sweeps < race::kMinSweeps) return;
    // con el mismo margen que las recomendaciones (race::kMoveKeepGainDb): si ya lo decia, sigue mientras no baje de
    // ahi; si no, no alterna con OK por unas decimas
    const bool was = i < noBetter_.size() && noBetter_[i];
    if (h.penalty >= (was ? race::kMoveKeepGainDb : race::kMoveMinGainDb)) {
        // su canal es el problema. En carrera, solo eso: a donde cambiarlo se decide al parar, para la siguiente
        // (moves_); parada, no hay otro libre compatible claramente mejor
        noBetter = true;
        tip = 5.0 * h.intruders > h.sweeps ? tr("Someone else is transmitting on top of it.")
                                           : tr("Interference or WiFi on its channel.");
        if (auto_.running()) {
            rec = tr("Channel problem");
            col = red;
        } else {
            rec = tr("No better free channel");
            tip += QLatin1Char(' ') + tr("No free channel compatible with the other pinned ones would be clearly "
                                         "better: unpin one or add bands.");
            col = orange;
        }
    } else if (h.snr_low < kLowSnrDb || h.lost > 0) {
        rec = tr("Weak video: not the channel");
        tip = tr("Weak video on a clean channel: changing channel would not fix it. Check its antennas, VTX "
                 "power and distance.");
        col = orange;
    } else {
        rec = tr("OK");
        col = green;
    }
}

void ChannelAnalyzer::logRaceRow(int i, const QString &rec, const QString &tip, const QColor &col) {
    // al log y al Historial, en carrera: el canal y como va, solo cuando cambia (OK, problema del canal, video
    // flojo). A donde cambiarlo no: eso es para la carrera siguiente, al parar (nextRaceMoves)
    const race::ChannelHealth &h = race_.health()[i];
    const QString key = chName(h.ch) + QLatin1Char('|') + rec;
    while (raceLogKeys_.size() <= i) raceLogKeys_ << QString();
    if (!auto_.running() || race_.sweeps() < race::kMinSweeps) return;
    const bool changed = !rec.isEmpty() && raceLogKeys_[i] != key;
    raceLogKeys_[i] = key;
    if (!changed) return;
    const QString seenTxt = h.seen > 0 ? QStringLiteral("SNR %1/%2 dB, calidad %3 dB")
                                             .arg(h.snr_med, 0, 'f', 0)
                                             .arg(h.snr_low, 0, 'f', 0)
                                             .arg(h.quality, 0, 'f', 0)
                                       : QStringLiteral("piloto no visto");
    KP_LOGI("carrera: %s %.0f MHz: %s%s%s [%s, cortes %d, intrusos %d %%, interferencia %.1f dB, %d barridos]",
            qUtf8Printable(chName(h.ch)), h.ch.mhz, qUtf8Printable(rec), tip.isEmpty() ? "" : " - ",
            qUtf8Printable(tip), qUtf8Printable(seenTxt), h.lost,
            h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0, h.channel_cost, h.sweeps);
    const QString stats = RaceHistory::healthText(h, false);
    const bool noBetter = i < noBetter_.size() && noBetter_[i];
    addEvent(col == goodColour() ? Ev::Ok : noBetter ? Ev::Problem : Ev::Warn, chName(h.ch), rec, tip, i, stats);
}

QString ChannelAnalyzer::raceStateText() const {
    const int n = static_cast<int>(race_.health().size()), sw = race_.sweeps();
    if (pinned_.isEmpty()) return tr("Pin the channels you have given to the pilots first (Channels tab), or choose a heat.");
    if (auto_.armed())
        return tr("Waiting for the pilots: %1 of %2 on their pinned channels. Tracking starts by itself.")
            .arg(auto_.present()).arg(armWant());
    if (!auto_.running() && sw > 0) return tr("Tracking stopped after %n sweep(s).", nullptr, sw);
    if (!auto_.running() && startWhenUp_->isChecked())
        return tr("Press the button before the start: tracking starts by itself when %n pilot(s) are on their "
                  "pinned channels.", nullptr, armWant());
    if (!auto_.running())
        return session_.running() ? tr("Press Start race when the race starts.")
                                  : tr("Start the analysis, then press Start race when the race starts.");
    if (sw < race::kMinSweeps) return tr("Learning the channels: sweep %1 of %2...").arg(sw).arg(race::kMinSweeps);
    return tr("Following %n pinned channel(s): %1 sweeps.", nullptr, n).arg(sw);
}

QString ChannelAnalyzer::moveText(const race::Move &m) {
    return QStringLiteral("→ %1  (%2 MHz, +%3 dB)")
        .arg(QString::fromStdString(m.to.name))
        .arg(m.to.mhz, 0, 'f', 0)
        .arg(m.gain_db, 0, 'f', 0);
}

void ChannelAnalyzer::nextRaceMoves() {
    // Los cambios de canal, para la carrera siguiente: una vez, al parar, con todo lo de la carrera. En plena
    // carrera no se mueve a nadie (habria que aterrizar), y calcularlo en cada barrido alternaba "-> R6 +3 dB" y "sin
    // canal mejor" con mejoras rondando el umbral (medido: el 5-12, R8 cuatro veces en 3 min)
    moves_.clear();
    const int n = static_cast<int>(race_.health().size());
    for (const auto &m : race_.suggest_all(analogCands(), hdzCands()))
        if (m.from >= 0 && m.from < n && m.from < pinned_.size()) moves_.push_back(m);
    for (const auto &m : moves_)
        addEvent(Ev::Move, chName(race_.health()[m.from].ch), tr("For the next race: %1").arg(moveText(m)),
                 m.cause == race::Cause::Intruder ? tr("Someone else is transmitting on top of it.")
                                                  : tr("Interference or WiFi on its channel."),
                 m.from, RaceHistory::healthText(race_.health()[m.from], false), chName(m.to));
}

bool ChannelAnalyzer::addRaceRow(int i, bool worst, const QFont &bold) {
    const race::ChannelHealth &h = race_.health()[i];
    auto *it = new QTreeWidgetItem(raceTable_);
    it->setIcon(0, pinIcon(h.ch.hdzero ? kHdzColour : kAnalogColour));
    it->setText(0, raceLabel(i));
    it->setText(1, QString::number(h.ch.mhz, 'f', 0));
    if (h.seen > 0) {
        it->setText(2, QStringLiteral("%1 / %2 dB").arg(h.snr_med, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0));
        it->setText(6, QStringLiteral("%1 dB").arg(h.quality, 0, 'f', 0));
    } else {
        it->setText(2, h.sweeps > 0 ? tr("not seen") : QStringLiteral("-"));
        it->setText(6, QStringLiteral("-"));
    }
    it->setText(3, QString::number(h.lost));
    it->setText(4, QStringLiteral("%1 %").arg(h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0));
    it->setText(5, QStringLiteral("%1 dB").arg(h.channel_cost, 0, 'f', 1));
    QString rec, tip;
    QColor col;
    bool noBetter = false;
    rowAdvice(i, rec, tip, col, noBetter);
    if (noBetter_.size() <= i) noBetter_.resize(static_cast<int>(race_.health().size()));
    noBetter_[i] = noBetter;
    logRaceRow(i, rec, tip, col);
    it->setText(7, rec);
    // lo que hay que hacer, solo en la ayuda de la tabla (en vivo); al Historial y al informe no les sirve
    const bool move = std::any_of(moves_.begin(), moves_.end(), [i](const race::Move &m) { return m.from == i; });
    if (move) tip += QLatin1Char(' ') + tr("Tell the pilot, then Apply (right-click: only this one).");
    if (auto_.running() && noBetter)
        tip += QLatin1Char(' ') + tr("Which channel to change it to comes when the race stops, for the next one.");
    if (!tip.isEmpty()) it->setToolTip(7, tip);
    if (col.isValid()) it->setForeground(7, col);
    it->setFont(7, bold);
    if (worst) {
        for (int c = 0; c < raceTable_->columnCount(); c++) {
            it->setBackground(c, withAlpha(badColour(), 50));
            if (c != 7) it->setFont(c, bold);
        }
        it->setToolTip(0, tr("The worst video so far"));
    }
    return rec.isEmpty() || col == goodColour();  // OK (verde) o sin nada que decir
}

QString ChannelAnalyzer::raceAdviceText(bool allOk) const {
    // parada la carrera: los cambios para la siguiente (todos a la vez son compatibles) o que no hace falta ninguno
    if (!moves_.empty()) {
        QStringList l;
        for (const auto &m : moves_)
            l << QStringLiteral("<b>%1</b> → <b>%2</b>").arg(raceLabel(m.from), chName(m.to));
        return tr("For the next race: %1. Tell the pilots, then Apply.").arg(l.join(QStringLiteral(", ")));
    }
    if (!auto_.running() && race_.sweeps() >= race::kMinSweeps && race_.worst() >= 0 && allOk)
        return tr("No change needed for the next race: no pilot would clearly do better on another free channel.");
    return QString();
}

void ChannelAnalyzer::updateRace() {
    if (!raceTable_) return;
    updateRaceControls();
    raceTable_->clear();
    QFont bold = raceTable_->font();
    bold.setBold(true);
    const int n = static_cast<int>(race_.health().size()), worst = race_.worst();
    bool allOk = true;
    for (int i = 0; i < n; i++) allOk = addRaceRow(i, i == worst && n > 1, bold) && allOk;
    if (n == 0)  // antes de la carrera: los que se van a seguir, a la espera
        for (const Pin &p : pinned_) {
            auto *it = new QTreeWidgetItem(raceTable_, {pinText(p)});
            it->setIcon(0, pinIcon(p.hdzero ? kHdzColour : kAnalogColour));
            for (int c = 1; c < 7; c++) it->setText(c, QStringLiteral("-"));
        }
    for (int c = 0; c < 7; c++) raceTable_->resizeColumnToContents(c);
    raceState_->setText(raceStateText());
    // lo que pasa, en el color del texto; lo que hay que hacer, como ayuda (secundario)
    raceState_->setForegroundRole(auto_.running() || auto_.armed() ? QPalette::WindowText : QPalette::PlaceholderText);
    raceAdvice_->setText(raceAdviceText(allOk));
    if (auto_.running()) {
        history_->syncHealth(race_.health());
        if (historyShown()) history_->refreshPilots();  // su video, en vivo
    }
    raceAdvice_->setStyleSheet(moves_.empty() ? QString() : QStringLiteral("color:%1;").arg(badColour().name()));
    applyBtn_->setText(moves_.size() > 1 ? tr("Apply all (%1)").arg(moves_.size()) : tr("Apply"));
    applyBtn_->setVisible(!moves_.empty());
}

std::vector<race::Move> ChannelAnalyzer::stillValid(const std::vector<race::Move> &moves) const {
    std::vector<race::Move> out;
    if (auto_.running()) return out;  // solo parada la carrera: son para la siguiente
    for (const auto &m : moves)
        for (const auto &cur : moves_)
            if (cur.from == m.from && cur.to.name == m.to.name && cur.to.hdzero == m.to.hdzero) {
                out.push_back(cur);
                break;
            }
    return out;
}

bool ChannelAnalyzer::canApplyAlone(const race::Move &m) const {
    // calculadas una tras otra, una recomendacion cuenta con las anteriores ya aplicadas: sola, tiene que caber con
    // los fijados de ahora
    const auto &hs = race_.health();
    for (int j = 0; j < static_cast<int>(hs.size()); j++)
        if (j != m.from && std::abs(hs[j].ch.mhz - m.to.mhz) < advisor::min_spacing(hs[j].ch, m.to)) return false;
    return true;
}

void ChannelAnalyzer::applyMoves(const std::vector<race::Move> &moves) {
    bool any = false;
    for (const auto &m : moves) {
        if (m.from < 0 || m.from >= pinned_.size() || m.from >= static_cast<int>(race_.health().size())) continue;
        // solo cambia ese fijado: lo de los demas sigue (moved, no start)
        const advisor::Candidate &old = race_.health()[m.from].ch;
        addEvent(Ev::Applied, chName(old),
                 tr("Moved to %1 (%2 MHz)").arg(QString::fromStdString(m.to.name)).arg(m.to.mhz, 0, 'f', 0),
                 tr("Pinned for the next race."), m.from, QString(), chName(m.to));
        pinned_[m.from] = Pin{QString::fromStdString(m.to.name), m.to.hdzero, pinned_[m.from].pilot};  // el mismo
        // y en su manga: al elegirla otra vez (o editarla) sigue en el canal nuevo
        if (!pinned_[m.from].pilot.isEmpty())
            heats::assign(roster_, heatId_, pinned_[m.from].pilot, pinned_[m.from].name, m.to.hdzero);
        race_.moved(m.from, m.to);
        if (evidence_.open(m.from)) history_->episodeEnded(m.from, evidence_.episodes(m.from) - 1);  // canal nuevo
        evidence_.moved(m.from);
        any = true;
    }
    if (!any) return;
    if (!heatId_.isEmpty()) heats::save(appSettings(), roster_);
    updateShots();  // los canales nuevos
    // las aplicadas se quitan; las demas siguen a la vista (cada una cuenta con las anteriores: canApplyAlone)
    moves_.erase(std::remove_if(moves_.begin(), moves_.end(),
                                [&](const race::Move &cur) {
                                    return std::any_of(moves.begin(), moves.end(), [&](const race::Move &m) {
                                        return m.from == cur.from && m.to.name == cur.to.name;
                                    });
                                }),
                 moves_.end());
    savePins();
    updateAir();
    recompute();
    updateRace();
}
