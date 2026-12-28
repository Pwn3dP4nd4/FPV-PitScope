#include "elrs_analyzer.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "app_settings.h"
#include "card.h"
#include "collapsible.h"
#include "receiver_picker.h"
#include "log.h"
#include "plain_tip.h"
#include "wifi_labels.h"
#include "wrap_label.h"

#include <QAbstractTextDocumentLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QPixmap>
#include <QScrollBar>
#include <QTimer>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
// La banda que se barre: lo que el adaptador alcanza a 2,4 GHz (src/scan_plan.h, survey_plan_24)
constexpr double kSurveyLo = 2402, kSurveyHi = 2482;
constexpr int kAirHeight = 180;  // "En el aire", como poco

// un canal medido, como una marca de 5,8 GHz (color y, para daltonicos, forma); sin medir, gris
void drawLevel(QPainter &p, const QRectF &cell, elrs::Level l) {
    switch (l) {
    case elrs::Level::Clean: drawMark(p, cell, Mark::Good); return;
    case elrs::Level::Busy: drawMark(p, cell, Mark::Warn); return;
    case elrs::Level::Bad: drawMark(p, cell, Mark::Bad); return;
    case elrs::Level::Unknown: break;
    }
    p.fillRect(cell, kNeutralColour);
}

const QColor kWifiColour(0x40, 0x80, 0xe0);

QString pct(double f) {
    const double v = f * 100;
    if (v > 0 && v < 0.01) return QStringLiteral("< 0.01 %");
    return QStringLiteral("%1 %").arg(QLocale().toString(v, 'f', v < 1 ? 2 : v < 10 ? 1 : 0));
}

// datos de la ventana -> del recomendador (solo la banda de 2,4 GHz)
std::vector<elrs::Bin> toBins(const QVector<SpectrumPoint> &in) {
    std::vector<elrs::Bin> out;
    out.reserve(size_t(in.size()));
    for (const auto &p : in)
        if (p.mhz > 2300 && p.mhz < 2600) out.push_back({p.mhz, p.meanDb, p.peakDb, p.duty});
    return out;
}
}  // namespace

// ---- grafica ------------------------------------------------------------------------------------------------

ElrsView::ElrsView(QWidget *parent) : QWidget(parent) {
    setMinimumHeight(240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);  // el cursor de frecuencia sigue al raton sin pulsar
    clock_.start();
    anim_ = new QTimer(this);
    anim_->setInterval(60);
    connect(anim_, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

void ElrsView::setScanning(bool on) {
    scanning_ = on;
    if (on) {
        cellSeq_.clear();
        cellT_.clear();
        anim_->start();
    } else {
        anim_->stop();
    }
    update();
}

void ElrsView::setData(const QVector<SpectrumPoint> &bins, const elrs::Report &r) {
    // seq crece con cada paso medido: un MHz cuyo seq ha cambiado se acaba de volver a medir
    const qint64 t = clock_.elapsed();
    for (const auto &b : bins) {
        if (b.seq == 0) continue;
        const int c = int(std::floor(b.mhz));
        const auto it = cellSeq_.find(c);
        if (it != cellSeq_.end() && it.value() == b.seq) continue;
        cellSeq_[c] = b.seq;
        cellT_[c] = t;
    }
    bins_ = bins;
    report_ = r;
    update();
}

void ElrsView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());
    const QFontMetrics fm(font());
    Geometry g{fm};
    g.left = fm.horizontalAdvance(QStringLiteral("ELRS")) + 12;
    g.right = width() - 8;
    g.wifiRowH = fm.height() + 4;
    g.elrsRowH = fm.height() + 6;
    g.barTop = 5;
    g.barH = 6;
    g.top = g.barTop + g.barH + 6 + g.wifiRowH + 4;
    g.plotBottom = height() - g.elrsRowH - fm.height() - 12;
    left_ = g.left;
    right_ = g.right;
    drawGrid(p, g);
    drawSweepBar(p, g);
    drawUnreachable(p, g);
    drawWifi(p, g);
    drawSpectrum(p, g);
    drawAxis(p, g);
    drawChannels(p, g);
    drawSpan(p, g);
    drawCursor(p, g);
}

void ElrsView::drawCursor(QPainter &p, const Geometry &g) const {
    if (!mouseX_ || *mouseX_ < g.left || *mouseX_ > g.right) return;
    drawFreqCursor(p, palette(), *mouseX_, g.top, g.plotBottom, g.right, cursorText(g.mhz(*mouseX_), bins_));
}

QStringList ElrsView::cursorText(double mhz, const QVector<SpectrumPoint> &bins) {
    const int i = int(std::lround(mhz - elrs::kFirstMhz));  // el canal de ELRS que cae ahi (de 1 en 1 MHz)
    const bool onChannel = i >= 0 && i < elrs::kChannels && std::abs(mhz - elrs::channel_mhz(i)) <= 0.5;
    return freqCursorText(mhz, onChannel ? QStringLiteral("ELRS %1").arg(i + 1) : QString(), bins);
}

void ElrsView::drawSpan(QPainter &p, const Geometry &g) const {
    // el raton fuera del eje (en los margenes): hasta el borde
    const auto s = meter_.span(mouseX_ ? mhzAt(std::clamp(*mouseX_, left_, right_)) : std::nullopt);
    if (!s) return;
    ::drawSpan(p, palette(), g.x(s->first), g.x(s->second), g.top, g.plotBottom, g.left, g.right,
               spanText(s->first, s->second));
}

std::optional<double> ElrsView::mhzAt(double x) const {
    if (right_ <= left_ || x < left_ || x > right_) return std::nullopt;
    return kLo + (x - left_) / (right_ - left_) * (kHi - kLo);
}

void ElrsView::mouseMoveEvent(QMouseEvent *e) {
    mouseX_ = e->position().x();
    update();
    QWidget::mouseMoveEvent(e);
}

void ElrsView::mousePressEvent(QMouseEvent *e) {
    const auto mhz = mhzAt(e->position().x());
    if (e->button() != Qt::LeftButton || !mhz) return QWidget::mousePressEvent(e);
    meter_.press(*mhz, e->position().x());
    update();
}

void ElrsView::mouseReleaseEvent(QMouseEvent *e) {
    const auto mhz = mhzAt(std::clamp(e->position().x(), left_, right_));  // soltar fuera: hasta el borde
    if (e->button() != Qt::LeftButton || !mhz) return QWidget::mouseReleaseEvent(e);
    meter_.release(*mhz, e->position().x());
    update();
}

void ElrsView::leaveEvent(QEvent *e) {
    mouseX_.reset();
    update();
    QWidget::leaveEvent(e);
}

void ElrsView::drawGrid(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    QColor grid = pal.color(QPalette::Text);
    grid.setAlpha(70);
    for (int db = 10; db <= 40; db += 10) {
        p.setPen(QPen(grid, 1, Qt::DotLine));
        p.drawLine(QPointF(g.left, g.y(db)), QPointF(g.right, g.y(db)));
        p.setPen(pal.color(QPalette::Text));
        p.drawText(QRectF(0, g.y(db) - g.fm.height() / 2.0, g.left - 4, g.fm.height()), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(db));
    }
}

// barra de barrido: cada MHz, brillante al volver a medirse y apagandose; donde va ahora, una franja tenue
void ElrsView::drawSweepBar(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    const qint64 t = clock_.elapsed();
    QColor off = pal.color(QPalette::Text);
    off.setAlpha(30);
    for (int c = int(kSurveyLo); c < int(kSurveyHi); c++) {
        const QRectF cell(QPointF(g.x(c), g.barTop), QPointF(g.x(c + 1), g.barTop + g.barH));
        const auto it = cellT_.find(c);
        const double a = it == cellT_.end() ? 0 : std::clamp(1.0 - (t - it.value()) / double(kFadeMs), 0.0, 1.0);
        if (it == cellT_.end()) {
            p.fillRect(cell, off);
            continue;
        }
        QColor on = kSweepColour;
        on.setAlpha(60 + int(195 * a));
        p.fillRect(cell, on);
        if (scanning_ && a > 0.75) {
            QColor head = kSweepColour;
            head.setAlpha(int(45 * (a - 0.75) / 0.25));
            p.fillRect(QRectF(QPointF(g.x(c), g.barTop + g.barH), QPointF(g.x(c + 1), height() - g.elrsRowH - 4)), head);
        }
    }
}

// lo que el adaptador no alcanza: sombreado
void ElrsView::drawUnreachable(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    QColor shade = pal.color(QPalette::Text);
    shade.setAlpha(25);
    p.fillRect(QRectF(QPointF(g.x(kLo), g.top), QPointF(g.x(kSurveyLo), g.plotBottom)), shade);
    p.fillRect(QRectF(QPointF(g.x(kSurveyHi), g.top), QPointF(g.x(kHi), g.plotBottom)), shade);
}

// canales WiFi detectados: su ancho, tenue, y su numero arriba
void ElrsView::drawWifi(QPainter &p, const Geometry &g) const {
    std::vector<WifiLabel> labels;
    for (const auto &w : report_.wifi) {
        QColor c = kWifiColour;
        c.setAlpha(w.traffic ? 55 : 30);
        const QRectF band(QPointF(g.x(w.mhz - 8.3), g.top), QPointF(g.x(w.mhz + 8.3), g.plotBottom));
        p.fillRect(band, c);
        c.setAlpha(220);
        p.setPen(QPen(c, 1.5));
        p.drawLine(QPointF(band.left(), g.top - 2), QPointF(band.right(), g.top - 2));
        labels.push_back({band.center().x(), QStringLiteral("WiFi ") + withWifiNames(QString::number(w.ch), wifiNames_,
                                                                                     w.mhz, w.mhz)});
    }
    p.setPen(withAlpha(kWifiColour, 220));
    drawWifiLabels(p, std::move(labels), 2 * (g.x(kLo + 16.6) - g.x(kLo)), g.barTop + g.barH + 4, g.wifiRowH);
}

// espectro: rafagas (fondo naranja), picos (linea) y media (area)
void ElrsView::drawSpectrum(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    for (const auto &b : bins_) {
        if (b.mhz < kLo || b.mhz > kHi || b.duty < 0.02f) continue;
        p.fillRect(QRectF(QPointF(g.x(b.mhz - 0.08), g.top), QPointF(g.x(b.mhz + 0.08), g.plotBottom)),
                   withAlpha(kBurstColour, 20 + int(std::min(1.f, b.duty * 2) * 60)));
    }
    QPainterPath peak, mean;
    bool first = true;
    double lastMhz = 0;
    for (const auto &b : bins_) {
        if (b.mhz < kLo || b.mhz > kHi) continue;
        const double x = g.x(b.mhz);
        if (first || b.mhz - lastMhz > 0.5) {  // hueco (sin datos): otro tramo
            if (!first) mean.lineTo(g.x(lastMhz), g.plotBottom);
            peak.moveTo(x, g.y(b.peakDb));
            mean.moveTo(x, g.plotBottom);
        } else {
            peak.lineTo(x, g.y(b.peakDb));
        }
        mean.lineTo(x, g.y(b.meanDb));
        first = false;
        lastMhz = b.mhz;
    }
    if (!first) mean.lineTo(g.x(lastMhz), g.plotBottom);
    p.setPen(QPen(kPeakColour, 1));
    p.drawPath(peak);
    QColor fill = pal.color(QPalette::Highlight);
    p.setPen(QPen(fill, 1.5));
    fill.setAlpha(90);
    p.setBrush(fill);
    p.drawPath(mean);
    p.setBrush(Qt::NoBrush);
}

// eje de frecuencias
void ElrsView::drawAxis(QPainter &p, const Geometry &g) const {
    const QPalette pal = palette();
    p.setPen(pal.color(QPalette::Text));
    p.drawLine(QPointF(g.left, g.plotBottom), QPointF(g.right, g.plotBottom));
    // en un movil, cada 20 MHz: cada 10 los numeros se tocaban
    const int step = g.x(kLo + 10) - g.x(kLo) < g.fm.horizontalAdvance(QStringLiteral("2400")) * 1.25 ? 20 : 10;
    for (int f = 2400; f <= kHi; f += step) {
        p.drawLine(QPointF(g.x(f), g.plotBottom), QPointF(g.x(f), g.plotBottom + 3));
        p.drawText(QRectF(g.x(f) - 30, g.plotBottom + 3, 60, g.fm.height()), Qt::AlignCenter, QString::number(f));
    }
}

// los 80 canales de ELRS
void ElrsView::drawChannels(QPainter &p, const Geometry &g) const {
    const double rowTop = g.plotBottom + g.fm.height() + 8;
    p.drawText(QRectF(0, rowTop, g.left - 4, g.elrsRowH), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("ELRS"));
    for (const auto &c : report_.channels) {
        const QRectF cell(QPointF(g.x(c.mhz - 0.45), rowTop), QPointF(g.x(c.mhz + 0.45), rowTop + g.elrsRowH));
        drawLevel(p, cell, c.measured ? c.level : elrs::Level::Unknown);
    }
    if (report_.channels.empty())
        for (int i = 0; i < elrs::kChannels; i++) {
            const double m = elrs::channel_mhz(i);
            drawLevel(p, QRectF(QPointF(g.x(m - 0.45), rowTop), QPointF(g.x(m + 0.45), rowTop + g.elrsRowH)),
                      elrs::Level::Unknown);
        }
}

namespace {
// alto de una fila con el texto partido al ancho de su columna: QTreeView pide el tamano sin ancho
// (option.rect.setWidth(-1) en indexRowSizeHint; el estilo solo parte un rect valido) y la fila salia de una linea, con el resto recortado
class WrapDelegate : public QStyledItemDelegate {
public:
    explicit WrapDelegate(QTreeView *view) : QStyledItemDelegate(view), view_(view) {}
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyleOptionViewItem o = option;
        o.rect = QRect(0, 0, view_->header()->sectionSize(index.column()), QWIDGETSIZE_MAX);  // un rect valido
        return QStyledItemDelegate::sizeHint(o, index);
    }

private:
    QTreeView *view_;
};
}  // namespace

// ---- ventana --------------------------------------------------------------------------------------------------

ElrsAnalyzer::ElrsAnalyzer(Backend *backend, QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);

    v->setContentsMargins(12, 12, 12, 12);
    v->setSpacing(10);
    v->addLayout(buildHeader());
    settings_ = new Collapsible(buildControls(), QStringLiteral("elrsSettings"), QStringLiteral("elrs/settings"),
                                Collapsible::Initial::Closed);
    settings_->setFoldable(false);  // solo en un movil (setShape)
    v->addWidget(settings_);
    v->addWidget(buildVerdict());
    v->addLayout(buildResults());
    view_ = new ElrsView;
    v->addWidget(view_, 1);
    v->addWidget(buildLegendBlock());
    v->addWidget(buildWhy());

    connect(startBtn_, &QPushButton::clicked, this, &ElrsAnalyzer::toggle);
    connectSettings();

    connect(this, &ElrsAnalyzer::runningChanged, view_, &ElrsView::setScanning);
    link_ = new SurveyLink(receivers::Task::Analyzer24, backend, this);
    link_->setPrefer(receiver_->prefer());
    connect(link_, &SurveyLink::surveyUpdated, this, &ElrsAnalyzer::onSurvey);
    connect(link_, &SurveyLink::surveyStopped, this, &ElrsAnalyzer::onStopped);
    connect(link_, &SurveyLink::openChanged, this, &ElrsAnalyzer::updateOpen);
    connect(receiver_, &ReceiverPicker::changed, link_, &SurveyLink::setPrefer);

    retranslate();
    state_->setText(tr("Connect the adapter first."));
    resize(1000, 800);
    recompute();
}

// arriba: el titulo, parar solo y Empezar; debajo, como va el analisis
QLayout *ElrsAnalyzer::buildHeader() {
    auto *v = new QVBoxLayout;
    head_ = v;
    v->setSpacing(4);
    auto *row = new QHBoxLayout;
    headRow_ = row;
    title_ = makeHeading(kPageTitle);
    startBtn_ = new ActionButton(ActionButton::Action::Start);
    startBtn_->setObjectName(QStringLiteral("start"));
    startBtn_->setEnabled(false);
    startKey_ = pressWith(startBtn_, kStartStopKey);
    autoStop_ = new QCheckBox;
    autoStop_->setObjectName(QStringLiteral("autoStop"));
    autoStop_->setChecked(appSettings().value("elrs/autoStop", true).toBool());
    row->addWidget(title_, 1);
    row->addWidget(autoStop_);
    row->addWidget(startBtn_);
    v->addLayout(row);
    state_ = new QLabel;
    state_->setWordWrap(true);
    v->addWidget(state_);
    return v;
}

// los ajustes, en dos filas (en una no cabian en una ventana estrecha): lo que vuelas y dominio; pilotos y media
QWidget *ElrsAnalyzer::buildControls() {
    auto *box = new QWidget;
    auto *rows = settingsBox_ = new QVBoxLayout(box);
    rows->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    auto *row2 = new QHBoxLayout;
    rows->addLayout(row);
    rows->addLayout(row2);
    settingRows_ = {row, row2};
    // cada ajuste con su nombre al lado: en vertical, las filas pasan a columnas (setShape)
    const auto add = [](QBoxLayout *to, QWidget *label, QWidget *setting) {
        auto *pair = new QHBoxLayout;
        pair->addWidget(label);
        pair->addWidget(setting);
        to->addLayout(pair);
    };
    useLbl_ = new WrapLabel;
    use_ = new QComboBox;
    use_->setObjectName(QStringLiteral("use"));
    for (int i = 0; i < 3; i++) use_->addItem(QString(), i);
    use_->setCurrentIndex(qBound(0, appSettings().value("elrs/use", 1).toInt(), 2));
    regionLbl_ = new WrapLabel;
    region_ = new QComboBox;
    for (int i = 0; i < 2; i++) region_->addItem(QString(), i);
    region_->setMinimumWidth(90);  // sus textos son largos: en una ventana estrecha, recortados
    region_->setCurrentIndex(qBound(0, appSettings().value("elrs/region", 0).toInt(), 1));
    pilotsLbl_ = new WrapLabel;
    pilots_ = new QSpinBox;
    pilots_->setObjectName(QStringLiteral("pilots"));
    pilots_->setRange(0, 30);
    pilots_->setValue(appSettings().value("elrs/pilots", 0).toInt());
    memoryLbl_ = new WrapLabel;
    memory_ = new QComboBox;
    memory_->setObjectName(QStringLiteral("memory"));  // las pruebas
    for (int s : {3, 5, 10, 20}) memory_->addItem(QString(), s);
    memory_->setCurrentIndex(qBound(0, memory_->findData(elrsMemoryS(appSettings())), 3));
    add(row, useLbl_, use_);
    row->addSpacing(12);
    add(row, regionLbl_, region_);
    row->addStretch(1);
    add(row2, pilotsLbl_, pilots_);
    row2->addSpacing(12);
    add(row2, memoryLbl_, memory_);
    row2->addSpacing(12);
    receiver_ = new ReceiverPicker(receivers::Task::Analyzer24, "elrs/receiver");
    receiver_->hide();  // con un C5 enchufado (updateOpen)
    row2->addWidget(receiver_);
    row2->addStretch(1);
    return box;
}

// el veredicto, en grande y con su color, y debajo las cifras
QWidget *ElrsAnalyzer::buildVerdict() {
    verdictCard_ = new Card;
    auto *v = new QVBoxLayout(verdictCard_);
    v->setSpacing(2);
    verdict_ = makeHeading(kResult);
    verdict_->setObjectName(QStringLiteral("verdict"));
    summary_ = new QLabel;
    summary_->setObjectName(QStringLiteral("summary"));
    summary_->setWordWrap(true);
    v->addWidget(verdict_);
    v->addWidget(summary_);
    connectAdapter_ = new QPushButton;
    connectAdapter_->setObjectName(QStringLiteral("connectAdapter"));
    connectAdapter_->hide();
    connect(connectAdapter_, &QPushButton::clicked, this, &ElrsAnalyzer::connectAdapterAsked);
    v->addWidget(connectAdapter_, 0, Qt::AlignLeft);
    return verdictCard_;
}

// que poner en el Lua y, al lado, lo que hay en el aire
QLayout *ElrsAnalyzer::buildResults() {
    auto *row = new QHBoxLayout;
    results_ = row;
    row->setSpacing(10);
    luaCard_ = new Card(Card::Tone::Accent);
    luaCard_->setObjectName(QStringLiteral("luaCard"));
    auto *lv = new QVBoxLayout(luaCard_);
    luaTitle_ = makeHeading(kCardTitle);
    lua_ = new QLabel;
    lua_->setObjectName(QStringLiteral("lua"));
    lua_->setTextFormat(Qt::RichText);
    lua_->setWordWrap(true);
    lv->addWidget(luaTitle_);
    lv->addWidget(lua_);
    lv->addStretch(1);
    row->addWidget(luaCard_, 1);

    auto *air = air_ = new Card;
    auto *av = new QVBoxLayout(air);
    detectedTitle_ = makeHeading(kCardTitle);
    detected_ = new QTreeWidget;
    detected_->setObjectName(QStringLiteral("detected"));
    detected_->setFrameShape(QFrame::NoFrame);  // el marco es la tarjeta
    detected_->setRootIsDecorated(false);
    detected_->setColumnCount(4);
    // tan alta como la tarjeta de al lado: la altura que pide una lista por defecto dejaba hueco en las dos
    detected_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    // el minimo, en la tarjeta: con Ignored y textos que se parten en lineas, Qt no tiene en cuenta el de la lista,
    // y sin el Lua al lado (antes de medir) salia aplastada
    air->setMinimumHeight(kAirHeight);
    detected_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    // sin esto (activado en las listas), la ultima no baja de 100 px y en un movil se salia
    detected_->header()->setStretchLastSection(false);
    // la senal y la actividad, en lo que dejan las cifras y partidas en lineas: a todo su ancho, a 1000 px la
    // actividad salia cortada y con barra horizontal (por la fila de las emisoras que saltan, la de nombre mas largo)
    detected_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    detected_->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    detected_->setWordWrap(true);
    detected_->setTextElideMode(Qt::ElideNone);
    detected_->setItemDelegate(new WrapDelegate(detected_));
    // y al cambiar el ancho de una columna, QTreeView no vuelve a pedir el alto de las filas. En cola: no rehacer el
    // reparto dentro del propio cambio de tamano
    connect(detected_->header(), &QHeaderView::sectionResized, detected_, [this] {
        QMetaObject::invokeMethod(this, &ElrsAnalyzer::fitAir, Qt::QueuedConnection);
    });
    av->addWidget(detectedTitle_);
    av->addWidget(detected_, 1);
    row->addWidget(air, 1);
    return row;
}

// las explicaciones, plegadas la primera vez. Enteras (tan altas como su texto): se desplaza la pagina
QWidget *ElrsAnalyzer::buildWhy() {
    tips_ = new QTextBrowser;
    tips_->setOpenExternalLinks(true);
    tips_->setFrameShape(QFrame::NoFrame);
    tips_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(tips_->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, tips_,
            [this](const QSizeF &s) { tips_->setFixedHeight(int(std::ceil(s.height()))); });
    auto *body = new QWidget;  // Collapsible le pone su nombre al bloque
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(0, 0, 0, 0);
    tips_->setObjectName(QStringLiteral("tips"));
    v->addWidget(tips_);
    why_ = new Collapsible(body, QStringLiteral("why"), QStringLiteral("elrs/why"), Collapsible::Initial::Closed);
    return why_;
}

namespace {
// las muestras de la leyenda de la grafica (22x12)
enum class GraphKey { Mean, Peaks, Bursts, Wifi, Sweep };
constexpr int kGraphSwatches = 5;

QPixmap graphSwatch(GraphKey kind, const QPalette &pal) {
    QPixmap px(22, 12);
    px.fill(Qt::transparent);
    QPainter q(&px);
    const QRect r(0, 0, 22, 12);
    switch (kind) {
    case GraphKey::Mean: {
        QColor hl = pal.color(QPalette::Highlight);
        hl.setAlpha(90);
        q.fillRect(r.adjusted(0, 4, 0, 0), hl);
        q.setPen(QPen(pal.color(QPalette::Highlight), 1.5));
        q.drawLine(0, 4, 22, 4);
        break;
    }
    case GraphKey::Peaks:
        q.setPen(QPen(kPeakColour, 2));
        q.drawLine(0, 8, 7, 3);
        q.drawLine(7, 3, 14, 9);
        q.drawLine(14, 9, 22, 2);
        break;
    case GraphKey::Bursts:
        q.fillRect(r, withAlpha(kBurstColour, 70));
        break;
    case GraphKey::Wifi: {
        QColor c = kWifiColour;
        c.setAlpha(60);
        q.fillRect(r, c);
        c.setAlpha(220);
        q.setPen(QPen(c, 2));
        q.drawLine(0, 1, 22, 1);
        break;
    }
    case GraphKey::Sweep:
        q.fillRect(r.adjusted(0, 3, 0, -3), kSweepColour);
        break;
    }
    return px;
}

// la muestra de un nivel de canal de ELRS (una marca de su color)
QPixmap levelSwatch(elrs::Level l) {
    QPixmap px(22, 12);
    px.fill(Qt::transparent);
    QPainter q(&px);
    drawLevel(q, QRectF(QRect(0, 0, 22, 12).adjusted(5, 0, -5, 0)), l);
    return px;
}
}  // namespace

// muestras de la leyenda y su texto (legendText_, en orden); su sitio, en placeLegend. Las muestras se vuelven a
// dibujar al cambiar los colores (redrawSwatches)
void ElrsAnalyzer::addSwatches(const QVector<Swatch> &swatches) {
    for (const Swatch &s : swatches) {
        auto *sw = new QLabel;
        if (!s.name.isEmpty()) sw->setObjectName(s.name);  // las pruebas
        sw->setPixmap(s.draw());
        swatches_.push_back({sw, s.draw});
        legendText_ << new WrapLabel;
    }
}

// Las muestras: la grafica en una fila y los canales de ELRS en otra; en un movil en vertical (a ~390 px no cabian ni
// dos), en dos columnas debajo de su titulo
void ElrsAnalyzer::placeLegend(bool narrow) {
    while (QLayoutItem *item = legendGrid_->takeAt(0)) delete item;  // los controles siguen: solo cambian de celda
    const int perRow = narrow ? 2 : int(swatches_.size());
    int row = 0, next = 0;
    const auto block = [&](QLabel *title, int count) {
        legendGrid_->addWidget(title, row, 0, 1, narrow ? 4 : 1);
        if (narrow) row++;
        for (int i = 0; i < count; i++, next++) {
            const int col = (narrow ? 0 : 1) + 2 * (i % perRow);
            legendGrid_->addWidget(swatches_[size_t(next)].first, row + i / perRow, col);
            legendGrid_->addWidget(legendText_[next], row + i / perRow, col + 1);
        }
        row += (count + perRow - 1) / perRow;
    };
    block(legendGraph_, kGraphSwatches);
    block(legendElrs_, int(swatches_.size()) - kGraphSwatches);
}

Collapsible *ElrsAnalyzer::buildLegendBlock() {
    auto *legend = legendGrid_ = new QGridLayout;
    legend->setContentsMargins(4, 2, 4, 0);
    legend->setHorizontalSpacing(6);
    legend->setVerticalSpacing(2);
    legendGraph_ = new QLabel;
    legendElrs_ = new QLabel;
    const auto graph = [this](GraphKey k) { return Swatch{[this, k] { return graphSwatch(k, palette()); }, {}}; };
    const auto level = [](elrs::Level l, const char *name) {
        return Swatch{[l] { return levelSwatch(l); }, QLatin1String(name)};
    };
    addSwatches({graph(GraphKey::Mean), graph(GraphKey::Peaks), graph(GraphKey::Bursts), graph(GraphKey::Wifi),
                 graph(GraphKey::Sweep)});
    // los niveles en el orden limpio..sin medir
    addSwatches({level(elrs::Level::Clean, "swatchClean"), level(elrs::Level::Busy, "swatchSome"),
                 level(elrs::Level::Bad, "swatchBusy"), level(elrs::Level::Unknown, "")});
    placeLegend(false);
    legend->setColumnStretch(2 * kGraphSwatches + 1, 1);  // lo que sobra, a la derecha
    auto *legendBox = new QWidget;  // muestras y nota, plegables
    auto *lv = new QVBoxLayout(legendBox);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->addLayout(legend);
    legendNote_ = new QLabel;
    legendNote_->setWordWrap(true);
    {
        QPalette np = legendNote_->palette();
        QColor c = np.color(QPalette::WindowText);
        c.setAlpha(150);
        np.setColor(QPalette::WindowText, c);
        legendNote_->setPalette(np);
        QFont f = legendNote_->font();
        f.setPointSizeF(f.pointSizeF() * 0.9);
        legendNote_->setFont(f);
    }
    lv->addWidget(legendNote_);
    legend_ = new Collapsible(legendBox, QStringLiteral("legend"), QStringLiteral("elrs/legend"));
    return legend_;
}

// En un movil: los ajustes, plegados (abiertos llenaban la pantalla y el resultado quedaba debajo). En vertical,
// ademas, de uno en uno, y lo que hay en el aire debajo del Lua: a lo ancho no caben (pedia ~575 px)
void ElrsAnalyzer::setShape(ScreenShape shape) {
    const bool portrait = portrait_ = shape == ScreenShape::Portrait;
    const auto direction = portrait ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    settings_->setFoldable(shape != ScreenShape::Desktop);
    for (QBoxLayout *row : settingRows_) row->setDirection(direction);
    results_->setDirection(direction);
    const auto bars = portrait ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded;
    detected_->setVerticalScrollBarPolicy(bars);
    detected_->setHorizontalScrollBarPolicy(bars);
    fitAir();
    placeLegend(portrait);
    placeHeader(shape);
    updateLua();
}

// En un movil en vertical, "En el aire" mide lo que sus filas: sin el Lua al lado que le de altura, la lista se
// desplazaba por dentro, y con el dedo, dentro de una pagina que tambien se desplaza, es incomodo
void ElrsAnalyzer::fitAir() {
    detected_->doItemsLayout();  // el alto de cada fila, con el ancho de ahora
    int rows = 0;
    if (portrait_)
        for (int i = 0; i < detected_->topLevelItemCount(); i++)
            rows += detected_->visualItemRect(detected_->topLevelItem(i)).height();
    const QMargins m = air_->layout()->contentsMargins();
    const int around = m.top() + m.bottom() + detectedTitle_->sizeHint().height() + air_->layout()->spacing() +
                       detected_->header()->sizeHint().height();
    air_->setMinimumHeight(std::max(kAirHeight, rows > 0 ? around + rows : 0));
}

// "Parar solo", junto a Empezar; en un movil es un ajuste mas, que al lado del titulo dejaba Empezar fuera. En
// horizontal, sin titulo (la barra de secciones ya lo dice) y con el estado en su linea, como Canales 5,8
void ElrsAnalyzer::placeHeader(ScreenShape shape) {
    const bool landscape = shape == ScreenShape::Landscape;
    title_->setVisible(!landscape);
    headRow_->removeWidget(state_);
    head_->removeWidget(state_);
    if (landscape) headRow_->insertWidget(0, state_, 1);
    else head_->addWidget(state_);
    if (shape == ScreenShape::Desktop) headRow_->insertWidget(1, autoStop_);
    else settingsBox_->addWidget(autoStop_);
}

// los ajustes: se guardan y se aplican al momento
void ElrsAnalyzer::connectSettings() {
    connect(use_, &QComboBox::currentIndexChanged, this, [this] {
        appSettings().setValue("elrs/use", use_->currentIndex());
        run_.candVerdict = elrs::Verdict::Unknown;  // al momento, sin esperar
        run_.tipsT = -1e9;
        recompute();
    });
    connect(pilots_, &QSpinBox::valueChanged, this, [this](int n) {
        appSettings().setValue("elrs/pilots", n);
        run_.candVerdict = elrs::Verdict::Unknown;  // al momento, sin esperar
        run_.tipsT = -1e9;
        recompute();
    });
    connect(region_, &QComboBox::currentIndexChanged, this, [this] {
        appSettings().setValue("elrs/region", region_->currentIndex());
        run_.candVerdict = elrs::Verdict::Unknown;  // al momento, sin esperar
        run_.tipsT = -1e9;
        recompute();
    });
    connect(autoStop_, &QCheckBox::toggled, this, [](bool on) { appSettings().setValue("elrs/autoStop", on); });
    connect(memory_, &QComboBox::currentIndexChanged, this, [this] {
        const int s = memory_->currentData().toInt();
        appSettings().setValue("elrs/memoryS", s);
        if (session_.running()) link_->setMemory(s);
    });

}

void ElrsAnalyzer::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    if (e->type() == QEvent::PaletteChange) redrawSwatches();  // otro tema
    QWidget::changeEvent(e);
}

void ElrsAnalyzer::retranslate() {
    title_->setText(tr("ELRS 2.4 GHz"));
    useLbl_->setText(tr("I fly"));
    use_->setItemText(0, tr("Racing"));
    use_->setItemText(1, tr("Freestyle"));
    use_->setItemText(2, tr("Long range"));
    use_->setToolTip(tr("What you fly: it changes which packet rates are suggested"));
    regionLbl_->setText(tr("ELRS regulatory domain"));
    pilotsLbl_->setText(tr("Other ELRS pilots"));
    pilots_->setToolTip(tr("How many other pilots will fly ELRS 2.4 GHz at the same time as you (not counting you). "
                           "Their packets hop over the same 80 channels and sometimes meet yours. Pilots already "
                           "flying while you measure also show in the spectrum as short bursts."));
    region_->setItemText(0, tr("ISM 2.4 GHz (FCC, most countries)"));
    region_->setItemText(1, tr("EU LBT (CE_LBT)"));
    region_->setToolTip(tr("The 2.4 GHz regulatory domain your ELRS firmware was built with (shown as ISM2G4 or "
                           "CE_LBT). The EU build listens before transmitting above 10 mW and skips the packet when "
                           "the channel is busy."));
    memoryLbl_->setText(tr("Average"));
    settings_->setTitle(tr("Settings"));
    for (int i = 0; i < memory_->count(); i++)
        memory_->setItemText(i, tr("last %1 s").arg(memory_->itemData(i).toInt()));
    memory_->setToolTip(tr("How many recent seconds the graph and the advice average. Fewer: it follows changes "
                           "sooner; more: it also catches WiFi that only transmits now and then."));
    updateStartButton();
    autoStop_->setText(tr("Stop when the result is steady"));
    autoStop_->setToolTip(tr("Stop the analysis by itself once it has run for at least %1 s and the verdict and the "
                             "suggestions have not changed for %2 s; and after %3 s in any case.")
                              .arg(int(kMinRunS))
                              .arg(int(kSteadyS))
                              .arg(int(kMaxRunS)));
    detectedTitle_->setText(tr("On the air"));
    luaTitle_->setText(tr("In your radio's ExpressLRS Lua script:"));
    why_->setTitle(tr("Why, and more advice"));
    detected_->setHeaderLabels({tr("Signal"), tr("Frequency"), tr("Peak"), tr("Activity")});
    buildLegend();
    run_.tipsT = -1e9;
    run_.tipsHtml.clear();
    run_.shownKeys.clear();  // "En el aire": los textos, otra vez
    if (!session_.running() && session_.adapterOpen()) state_->setText(tr("Ready: press Start analysis."));
    else if (!session_.adapterOpen()) state_->setText(tr("Connect the adapter first."));
    recompute();
}

void ElrsAnalyzer::buildLegend() {
    if (!legendGraph_ || legendText_.size() < 9) return;
    legend_->setTitle(tr("Legend"));
    legendGraph_->setText(tr("Graph:"));
    legendElrs_->setText(tr("ELRS channels:"));
    const QString t[] = {tr("average level"), tr("peaks"),        tr("bursts"),  tr("WiFi network"), tr("sweep"),
                         tr("clean"),         tr("busy at times"), tr("busy often"), tr("not measured")};
    for (int i = 0; i < 9; i++) legendText_[i]->setText(t[i] + QStringLiteral("   "));
    legendNote_->setText(tr("dB over the adapter's noise floor, measured where the adapter is (the drone's receiver in "
                            "flight may hear more or less). This analyzer measures from 2402 MHz up: the two lowest "
                            "ELRS channels (2400.4 and 2401.4) are not measured, and near the band edges signals read "
                            "a few dB low."));
}


void ElrsAnalyzer::redrawSwatches() {
    for (const auto &[label, draw] : swatches_) label->setPixmap(draw());
}

void ElrsAnalyzer::refreshColours() {
    redrawSwatches();
    update();  // la grafica y la tabla toman los colores al pintar
}

void ElrsAnalyzer::setAdapterOpen(bool open) { link_->setRtlOpen(open); }

void ElrsAnalyzer::addEsp32c5(Backend *c5) {
    link_->addEsp32c5(c5);
}

void ElrsAnalyzer::updateOpen() {
    receiver_->setVisible(link_->canChoose());  // el C5 se enchufa y se desenchufa
    updateVerdict();                            // y sin el adaptador, lo dice
    // en marcha, su radio; parado, si hay alguna que pueda (con la preferencia del usuario)
    const bool open = session_.running() ? link_->radioOpen() : link_->canStart();
    bool lostRun;
    if (!session_.setAdapterOpen(open, &lostRun)) return;
    if (lostRun) {
        updateStartButton();
        emit runningChanged(false);
        if (link_->canStart()) return updateOpen();  // se perdio su radio, pero hay otra
    }
    startBtn_->setEnabled(open);
    if (!session_.running())
        state_->setText(open ? tr("Ready: press Start analysis.") : tr("Connect the adapter first."));
}

void ElrsAnalyzer::updateStartButton() {
    const bool on = session_.running();
    startBtn_->setAction(on ? ActionButton::Action::Stop : ActionButton::Action::Start);
    const QString start = tr("Start analysis"), stop = tr("Stop");
    startBtn_->reserveWidthFor({start, stop});
    startBtn_->setText(on ? stop : start);
    startBtn_->setToolTip(QStringLiteral("%1 (%2)").arg(startBtn_->text(), startKey_));
    if (link_) receiver_->setMeasuring(on ? link_->receiver() : receivers::Receiver::None);
}

void ElrsAnalyzer::toggle() {
    if (session_.running()) {
        stop();
        return;
    }
    if (link_->choose() == receivers::Receiver::None) return;  // sin radio (el boton ya estaria apagado)
    run_ = Run{};
    session_.start();
    updateStartButton();
    state_->setText(tr("Analysing %1-%2 MHz...").arg(kSurveyLo, 0, 'f', 0).arg(kSurveyHi, 0, 'f', 0));
    // primero runningChanged: la ventana principal deja al otro analizador (abandon) antes de pedir este barrido
    emit runningChanged(true);
    link_->setMemory(memory_->currentData().toInt());
    link_->survey(kSurveyLo, kSurveyHi);
    recompute();
}

void ElrsAnalyzer::stop() {
    if (!session_.stop()) return;
    showStopped(run_.last.sweeps > 0 ? tr("Stopped after %n sweep(s).", nullptr, run_.last.sweeps)
                                 : tr("Ready: press Start analysis."));
    link_->stop();  // su surveyStopped llega en cola: SurveySession lo descuenta
    emit runningChanged(false);
}

void ElrsAnalyzer::showStopped(const QString &state) {
    updateStartButton();
    state_->setText(state);
}

void ElrsAnalyzer::abandon(const QString &why) {
    if (!session_.abandon()) return;
    showStopped(why);
    emit runningChanged(false);
}

void ElrsAnalyzer::onStopped() {
    if (!session_.onStopped()) return;
    showStopped(tr("Stopped: the receiver went back to scanning or watching."));
    emit runningChanged(false);
}

void ElrsAnalyzer::onSurvey(const SurveyData &d) {
    if (!session_.running()) return;
    // el barrido de 5,8 GHz (de antes de empezar este, o del otro analizador): no es de aqui
    if (d.bins.isEmpty() || d.bins.front().mhz > 3000) return;
    session_.onData();
    run_.last = d;
    run_.sweeps = d.sweeps;
    state_->setText(tr("Analysing %1-%2 MHz: %n sweep(s) so far.", nullptr, d.sweeps)
                        .arg(kSurveyLo, 0, 'f', 0)
                        .arg(kSurveyHi, 0, 'f', 0));
    recompute();
}

elrs::Use ElrsAnalyzer::use() const { return static_cast<elrs::Use>(use_->currentIndex()); }
elrs::Region ElrsAnalyzer::region() const { return static_cast<elrs::Region>(region_->currentIndex()); }

void ElrsAnalyzer::recompute() {
    if (!summary_) return;
    run_.report = elrs::analyse(toBins(run_.last.bins), use(), region(), pilots_->value());
    const bool immediate = run_.candVerdict == elrs::Verdict::Unknown;  // empezar o un ajuste cambiado
    settleVerdict(immediate);
    // las cifras del resumen y la tira de canales, de un informe que dice lo mismo que el veredicto mostrado (si no,
    // durante su espera se contradecian: "banda limpia ... 12 muy ocupados") y como mucho una vez por barrido
    if (run_.shownVerdict == elrs::Verdict::Unknown ||
        (run_.report.verdict == run_.shownVerdict && (immediate || run_.sweeps != run_.shownSweep))) {
        run_.shownReport = run_.report;
        run_.shownSweep = run_.sweeps;
    }
    view_->setData(run_.last.bins, run_.shownReport);  // el espectro, al momento; WiFi y canales, del informe mostrado
    updateVerdict();
    updateLua();
    updateDetected();
    updateTips();
    checkSteady();
}

void ElrsAnalyzer::updateVerdict() {
    const elrs::Report &r = run_.shownReport;
    // solo con el C5 (receivers::canDo): el aviso rojo de la ventana no sale, que hay una radio conectada, y "pulsa
    // Empezar" no se puede
    const bool onlyC5 = r.measured == 0 && !session_.running() && link_->canChoose() && !link_->canStart();
    connectAdapter_->setText(tr("Connect adapter"));
    connectAdapter_->setVisible(onlyC5);
    if (onlyC5) {
        verdictCard_->setTone(Card::Tone::Warn);
        verdict_->setText(tr("Not possible with the ESP32-C5"));
        summary_->setText(tr("The ESP32-C5 cannot measure 2.4 GHz yet: this analyzer needs the RTL8812BU adapter. "
                             "Plug it in and connect it here; the ESP32-C5 stays connected."));
        return;
    }
    switch (run_.shownVerdict) {
    case elrs::Verdict::Clean: verdictCard_->setTone(Card::Tone::Good); break;
    case elrs::Verdict::Moderate: verdictCard_->setTone(Card::Tone::Warn); break;
    case elrs::Verdict::Heavy: verdictCard_->setTone(Card::Tone::Bad); break;
    case elrs::Verdict::Unknown: verdictCard_->setTone(Card::Tone::Neutral); break;
    }
    verdict_->setText(r.measured == 0 && !session_.running() ? tr("Not measured yet") : verdictText());
    if (r.measured == 0) {
        summary_->setText(session_.running()
                              ? tr("Wait for a few sweeps: the suggestions need most of the band measured.")
                              : tr("Press Start analysis. In a couple of sweeps (a few seconds) you will see how busy "
                                   "each ELRS channel is and how to set up ELRS for it."));
    } else {
        summary_->setText(tr("%1 of 80 ELRS channels measured: %2 clean, %3 busy at times, %4 busy often. About %5 "
                             "of the hops land on a busy moment.")
                              .arg(r.measured)
                              .arg(r.clean)
                              .arg(r.busy)
                              .arg(r.bad)
                              .arg(pct(r.hit)) +
                          (r.others > 0
                               ? QStringLiteral(" ") + tr("Other pilots would meet about %1 more.", nullptr,
                                                          r.others).arg(pct(r.pilot_hit))
                               : QString()));
    }
}

// solo depende del veredicto mostrado y de los ajustes: no salta con cada barrido
void ElrsAnalyzer::updateLua() {
    elrs::Report shown = run_.report;
    shown.verdict = run_.shownVerdict;
    const auto setup = elrs::lua_setup(shown, region());
    luaCard_->setVisible(setup.has_value());
    if (setup) lua_->setText(luaTable(*setup));
}

namespace {
// para el registro: las sugerencias por su nombre (elrs::Tip)
const char *const kTipNames[] = {"RateClean", "RateModerate", "RateHeavy", "Gemini",      "Pilots",
                                 "DynamicPower", "LbtBusy",  "OwnWifi",   "WifiOnTx",    "Hoppers",
                                 "Continuous", "Strong",     "Antennas",  "Telemetry",   "Band900"};
const char *const kVerdictNames[] = {"?", "limpia", "algo", "mucha"};

// clave de updateTips: "veredicto|uso|pilotos,tip,tip..."
struct TipsKey {
    int verdict = 0;
    QStringList rest;
    QSet<int> tips;
};
TipsKey parseKey(const QString &k) {
    TipsKey o;
    const QStringList parts = k.split(QLatin1Char(','));
    const QStringList head = parts.value(0).split(QLatin1Char('|'));
    o.verdict = head.value(0).toInt();
    o.rest = head.mid(1);
    for (int i = 1; i < parts.size(); i++) o.tips.insert(parts[i].toInt());
    return o;
}

// "veredicto limpia -> mucha +Gemini -RateClean ajustes" (para el log)
QString change_text(const TipsKey &a, const TipsKey &b) {
    const auto known = [](int v, int n) { return v >= 0 && v < n; };
    const int nTips = int(std::size(kTipNames));
    QStringList what;
    if (a.verdict != b.verdict && known(a.verdict, 4) && known(b.verdict, 4))
        what << QStringLiteral("veredicto %1 -> %2").arg(QLatin1String(kVerdictNames[a.verdict]),
                                                        QLatin1String(kVerdictNames[b.verdict]));
    for (int x : b.tips)
        if (!a.tips.contains(x) && known(x, nTips)) what << QStringLiteral("+%1").arg(QLatin1String(kTipNames[x]));
    for (int x : a.tips)
        if (!b.tips.contains(x) && known(x, nTips)) what << QStringLiteral("-%1").arg(QLatin1String(kTipNames[x]));
    if (a.rest != b.rest) what << QStringLiteral("ajustes");
    return what.join(QLatin1Char(' '));
}
}  // namespace

void ElrsAnalyzer::checkSteady() {
    if (!session_.running() || run_.shownVerdict == elrs::Verdict::Unknown) return;
    // lo que importa para configurar la emisora: el veredicto y que sugerencias salen (no sus cifras, ni cada fila de
    // "En el aire": una WiFi debil en el limite de la deteccion iba y venia y no dejaba parar nunca)
    const QString key = run_.currentTipsKey;
    const double t = session_.now();
    if (key != run_.steadyKey) {
        if (!run_.steadyKey.isEmpty()) noteChange(run_.steadyKey, key, t);
        run_.steadyKey = key;
        run_.steadySince = t;
    }
    if (autoStop_->isChecked()) stopIfDone(t);
}

// lo que ha cambiado en la recomendacion (al log, y que fue para el texto de "sigue cambiando")
void ElrsAnalyzer::noteChange(const QString &from, const QString &to, double t) {
    const TipsKey a = parseKey(from), b = parseKey(to);
    KP_LOGI("elrs: cambia la recomendacion a los %.0f s (barrido %d): %s", t, run_.sweeps,
            qUtf8Printable(change_text(a, b)));
    run_.lastChange = a.verdict != b.verdict ? tr("the verdict") : tr("which suggestions apply");
}

// parar solo: con un minimo de tiempo, si la recomendacion lleva kSteadyS sin cambiar o si ya van
// kMaxRunS
void ElrsAnalyzer::stopIfDone(double t) {
    if (t < kMinRunS) return;
    const int sweeps = run_.sweeps;
    if (t - run_.steadySince >= kSteadyS) {
        KP_LOGI("elrs: parado solo a los %.0f s (barrido %d): %.0f s sin cambios", t, sweeps, t - run_.steadySince);
        stop();
        state_->setText(tr("Stopped by itself after %n sweep(s): the suggestions had not changed for %1 s. Start "
                           "again to measure anew.", nullptr, sweeps)
                            .arg(int(kSteadyS)));
    } else if (t >= kMaxRunS) {
        // la banda no se queda quieta (WiFi que van y vienen, una emisora que se enciende): con esto ya hay bastante
        KP_LOGI("elrs: parado solo a los %.0f s (barrido %d): sigue cambiando", t, sweeps);
        stop();
        state_->setText(tr("Stopped by itself after %1 s: the band keeps changing (last change: %2), so the suggestions "
                           "cover what was seen in that time. Start again to measure anew.")
                            .arg(int(kMaxRunS))
                            .arg(run_.lastChange));
    }
}

void ElrsAnalyzer::settleVerdict(bool immediate) {
    const elrs::Verdict v = run_.report.verdict;
    const double t = session_.now();
    if (v == elrs::Verdict::Unknown) {  // aun sin medir lo bastante (al empezar): nada que mostrar
        run_.shownVerdict = run_.candVerdict = v;
        return;
    }
    if (immediate || run_.shownVerdict == elrs::Verdict::Unknown) {
        run_.shownVerdict = run_.candVerdict = v;
        run_.candSince = t;
        return;
    }
    if (v == run_.shownVerdict) {
        run_.candVerdict = v;
        run_.candSince = t;
    } else if (v != run_.candVerdict) {
        run_.candVerdict = v;
        run_.candSince = t;
    } else if (t - run_.candSince >= kHoldS) {
        run_.shownVerdict = v;
    }
}

QString ElrsAnalyzer::verdictText() const {
    switch (run_.shownVerdict) {
    case elrs::Verdict::Clean: return tr("Clean band");
    case elrs::Verdict::Moderate: return tr("Some interference");
    case elrs::Verdict::Heavy: return tr("Heavy interference");
    case elrs::Verdict::Unknown: break;
    }
    return tr("Still measuring");
}

void ElrsAnalyzer::updateDetected() {
    const double t = session_.now();
    holdReport(t);
    // lo que lleva un rato sin verse, fuera (al parar, se queda lo ultimo)
    if (session_.running())
        for (auto it = run_.held.begin(); it != run_.held.end();)
            it = t - it->seen > kKeepS ? run_.held.erase(it) : std::next(it);
    QStringList keys = run_.held.keys();
    if (keys.isEmpty() && run_.report.measured > 0) keys << QStringLiteral("z:none");
    if (keys != run_.shownKeys) setDetectedRows(keys, t);
    showDetectedTexts(keys, t);
    if (portrait_) fitAir();
}

void ElrsAnalyzer::setWifiScanner(WifiScanner *s) {
    wifiScan_ = s;
    view_->setWifiNames(s);
    connect(s, &WifiScanner::changed, view_, qOverload<>(&QWidget::update));
    s->follow(this);
}

QString ElrsAnalyzer::wifiTitle(const elrs::Wifi &w) const {
    return withWifiNames(tr("WiFi channel %1").arg(w.ch), wifiScan_, w.mhz, w.mhz);
}

// lo que dice el ultimo informe, en run_.held (una fila por clave; el orden de las claves es el de la lista)
void ElrsAnalyzer::holdReport(double t) {
    const auto put = [&](const QString &key, const QStringList &cols, const QColor &colour) {
        run_.held[key] = Held{cols, colour, t};
    };
    for (const auto &w : run_.report.wifi)
        put(QStringLiteral("a:%1").arg(w.ch, 2, 10, QLatin1Char('0')),
            {wifiTitle(w), QStringLiteral("%1 MHz").arg(w.mhz, 0, 'f', 0),
             QStringLiteral("%1 dB").arg(w.peak_db, 0, 'f', 0),
             w.traffic ? tr("traffic, %1 of the time").arg(pct(w.duty)) : tr("beacons only (idle)")},
            kWifiColour);
    for (const auto &e : run_.report.other) {
        const QString pk = QStringLiteral("%1 dB").arg(e.peak_db, 0, 'f', 0);
        switch (e.kind) {
        case elrs::Other::Hoppers:
            put(QStringLiteral("b:hop"),
                {tr("Hopping signals (ELRS, Bluetooth, other radios)"), tr("whole band"), pk,
                 tr("short bursts in %1 of the channels").arg(pct(e.share))},
                QColor());
            break;
        case elrs::Other::Continuous:
            // por MHz redondeados a 5: la misma senal no cambia de fila por medio MHz
            put(QStringLiteral("c:%1").arg(int(std::lround((e.lo_mhz + e.hi_mhz) / 10)) * 5),
                {tr("Continuous signal"), QStringLiteral("%1-%2 MHz").arg(e.lo_mhz, 0, 'f', 1).arg(e.hi_mhz, 0, 'f', 1),
                 pk, tr("always on")},
                QColor());
            break;
        case elrs::Other::Strong:
            put(QStringLiteral("d:strong"),
                {tr("Very strong signal nearby"), QStringLiteral("%1 MHz").arg((e.lo_mhz + e.hi_mhz) / 2, 0, 'f', 1), pk,
                 QString()},
                QColor());
            break;
        }
    }
}

// otras filas: rehacer la lista (conservando el desplazamiento); los textos los pone showDetectedTexts
void ElrsAnalyzer::setDetectedRows(const QStringList &keys, double t) {
    if (session_.running())
        KP_LOGI("elrs: en el aire a los %.0f s: %s", t, qUtf8Printable(keys.join(QLatin1Char(' '))));
    const int scroll = detected_->verticalScrollBar()->value();
    detected_->clear();
    for (const auto &k : keys) {
        auto *it = new QTreeWidgetItem(detected_);
        if (k == QLatin1String("z:none")) it->setText(0, tr("Nothing besides noise"));
    }
    detected_->verticalScrollBar()->setValue(scroll);
    run_.shownKeys = keys;
}

// los textos de cada fila, en su sitio (solo los que cambian); lo visto hace un rato, mas tenue
void ElrsAnalyzer::showDetectedTexts(const QStringList &keys, double t) {
    for (int r = 0; r < keys.size(); r++) {
        const auto it = run_.held.constFind(keys[r]);
        if (it == run_.held.constEnd()) continue;
        QTreeWidgetItem *item = detected_->topLevelItem(r);
        for (int c = 0; c < it->cols.size(); c++)
            if (item->text(c) != it->cols[c]) {
                item->setText(c, it->cols[c]);
                item->setToolTip(c, plainTip(it->cols[c]));  // una columna estrecha corta el texto
            }
        // visto hace un rato (no en este barrido): mas tenue
        const bool stale = t - it->seen > kDimS;
        for (int c = 0; c < 4; c++) {
            QColor fg = c == 0 && it->colour.isValid() ? it->colour : detected_->palette().color(QPalette::Text);
            if (stale) fg.setAlpha(120);
            item->setForeground(c, fg);
        }
    }
}

QString ElrsAnalyzer::rateAdvice(elrs::Verdict v) const {
    switch (use()) {
    case elrs::Use::Racing:
        if (v == elrs::Verdict::Clean)
            return tr("<b>Packet rate:</b> the band is clean: <b>F1000</b> or <b>F500</b> (FLRC, lowest latency) or "
                      "<b>500 Hz</b> (LoRa). The ELRS documentation recommends 500 Hz or faster for racing.");
        if (v == elrs::Verdict::Moderate)
            return tr("<b>Packet rate:</b> <b>500 Hz</b> (LoRa: the ELRS documentation notes that 2.4 GHz LoRa "
                      "handles WiFi noise very well) or <b>D500</b>, which sends every packet twice on 2 different "
                      "frequencies (higher LQ, a little more latency).");
        return tr("<b>Packet rate:</b> <b>D250</b> (every packet 4 times across 3 frequencies) or <b>D500</b> (twice "
                  "on 2 frequencies): higher LQ, a little more latency. Avoid F1000/F500 without repeats.");
    case elrs::Use::Freestyle:
        if (v == elrs::Verdict::Clean)
            return tr("<b>Packet rate:</b> <b>250 Hz</b> or <b>500 Hz</b> (LoRa): good range and response. F500 also "
                      "works in a clean band.");
        if (v == elrs::Verdict::Moderate)
            return tr("<b>Packet rate:</b> <b>250 Hz</b> (LoRa, more sensitive) or <b>D500</b> (every packet twice on "
                      "2 different frequencies). Avoid F1000.");
        return tr("<b>Packet rate:</b> <b>D250</b> (every packet 4 times across 3 frequencies) or <b>150 Hz</b> / "
                  "<b>100 Hz Full</b> (LoRa, more sensitive).");
    case elrs::Use::LongRange:
        if (v == elrs::Verdict::Clean)
            return tr("<b>Packet rate:</b> <b>150 Hz</b> or <b>100 Hz Full</b> for range with good response; "
                      "<b>50 Hz</b> for the most range (the best sensitivity).");
        if (v == elrs::Verdict::Moderate)
            return tr("<b>Packet rate:</b> <b>50 Hz</b> or <b>100 Hz Full</b> (LoRa, the most sensitive): the link "
                      "margin is what keeps you flying through the interference.");
        return tr("<b>Packet rate:</b> <b>50 Hz</b>. For long range here, consider ELRS on 900 MHz instead.");
    }
    return {};
}

QString ElrsAnalyzer::modeTable() const {
    QString rows;
    for (const auto id : run_.report.modes) {
        const elrs::Mode &m = elrs::mode(id);
        rows += QStringLiteral("<tr><td>%1</td><td>%2</td><td align='right'>%3 dBm</td><td align='right'>%4</td></tr>")
                    .arg(QString::fromLatin1(m.name))
                    .arg(m.flrc ? QStringLiteral("FLRC") : QStringLiteral("LoRa"))
                    .arg(m.sensitivity)
                    .arg(pct(elrs::packet_loss(m, run_.report.hit, run_.report.others)));
    }
    const QString note =
        run_.report.others > 0
            ? tr("Estimate from what was measured and %n other pilot(s) flying the same mode. A packet that meets "
                 "another pilot's is often still received if it arrives stronger: take it as an upper bound.",
                 nullptr, run_.report.others)
            : tr("Estimate from what was measured: with repeats (D250, D500) a packet is lost only if every "
                 "frequency it goes out on is busy.");
    return QStringLiteral("<table cellspacing='0' cellpadding='3' style='margin-left:12px'><tr><th align='left'>%1</th>"
                          "<th align='left'>%2</th><th align='right'>%3</th><th align='right'>%4</th></tr>%5</table>"
                          "<p style='margin-left:12px'><small>%6</small></p>")
        .arg(tr("Mode"), tr("Modulation"), tr("Sensitivity"), tr("Packets lost (estimate)"), rows, note);
}

// Las etiquetas y los valores del menu del Lua no se traducen: en la emisora salen asi
QString ElrsAnalyzer::luaTable(const elrs::LuaSetup &s) const {
    QString rows;
    // la nota, al lado; en vertical, debajo: las tres columnas no bajaban de ~363 px, y en un movil no cabian
    const QString line = QStringLiteral("<tr><td>%1</td><td><b>%2</b></td>%3</tr>");
    const auto add = [&](const QString &name, const QString &value, const QString &note = {}) {
        const QString beside = portrait_ ? QString() : QStringLiteral("<td>%1</td>").arg(note);
        rows += line.arg(name, value, beside);
        if (portrait_ && !note.isEmpty()) rows += QStringLiteral("<tr><td colspan='2'>%1</td></tr>").arg(note);
    };
    const QString folder = QStringLiteral("TX Power &gt; ");
    add(QStringLiteral("Packet Rate"), QString::fromStdString(elrs::lua_rate(elrs::mode(s.rate))));
    add(QStringLiteral("Telem Ratio"), s.telem == elrs::Telem::Race ? QStringLiteral("Race") : QStringLiteral("Std"));
    if (s.gemini)
        add(QStringLiteral("Antenna Mode"), QStringLiteral("Gemini"),
            tr("only Gemini TX modules; Switch if the receiver is not true diversity"));
    add(folder + QStringLiteral("Max Power"), QStringLiteral("%1 mW").arg(s.max_mw),
        tr("a starting point, not from the ELRS documentation: never above your legal limit"));
    add(folder + QStringLiteral("Dynamic"), s.dynamic() ? QStringLiteral("Dyn") : QStringLiteral("Off"),
        s.dynamic() ? QString() : tr("Race turns telemetry off while armed"));
    return QStringLiteral("<table cellspacing='0' cellpadding='3'>%1</table><p>%2</p>")
        .arg(rows, tr("Set it on the ground, never in flight: changing the packet rate drops the link. If you come "
                      "from a Full rate, turn the receiver off first, because Switch Mode changes too."));
}

QString ElrsAnalyzer::tipText(elrs::Tip t) const {
    using elrs::Tip;
    switch (t) {
    case Tip::RateClean: return rateAdvice(elrs::Verdict::Clean);
    case Tip::RateModerate: return rateAdvice(elrs::Verdict::Moderate);
    case Tip::RateHeavy: return rateAdvice(elrs::Verdict::Heavy);
    case Tip::Gemini:
        return tr("<b>Gemini:</b> with a Gemini TX module and a true-diversity receiver, every packet goes out at once "
                  "on two frequencies 40 MHz apart: a hop that lands on a WiFi burst or on another pilot's packet is "
                  "not lost. It raises LQ, not range. The ELRS documentation recommends it for events with 6-8 "
                  "pilots. With a single-antenna receiver, leave the TX in Switch mode.");
    case Tip::Pilots:
        return tr("<b>%n other pilot(s):</b> about %1 of your packets would meet one of theirs on the same channel at "
                  "the same moment (all on 500 Hz; less with F500, which is on the air for less time). Use your own "
                  "binding phrase, never a common one: it sets your hop sequence. Turn off the radios of pilots who "
                  "are not flying: a handset left on in the pits still transmits.",
                  nullptr, run_.report.others)
            .arg(pct(run_.report.pilot_hit));
    case Tip::DynamicPower:
        return tr("<b>Dynamic Power:</b> set Max Power with some headroom (within your legal limit) and Dynamic to "
                  "Dyn: the TX lowers power while the link is good and jumps to the maximum when LQ drops. It needs "
                  "telemetry (not with Telem Ratio Off or Race); with an AUX switch, switch low forces Max Power.");
    case Tip::LbtBusy:
        return tr("<b>EU LBT (CE_LBT):</b> above 10 mW the radios listen before transmitting and skip the packet "
                  "when the channel is busy (EN 300 328). With this much activity more packets are skipped: fly "
                  "closer, or remove the sources nearby.");
    case Tip::OwnWifi: {
        QMap<int, QString> chs;  // por canal, con su nombre: es lo que dice si es tuya
        for (const auto &w : run_.report.wifi)
            if (w.peak_db >= elrs::kWifiStrongDb || w.traffic)
                chs[w.ch] = withWifiNames(QString::number(w.ch), wifiScan_, w.mhz, w.mhz).toHtmlEscaped();
        return tr("<b>WiFi:</b> strong network on channel %1 (%n network(s)). If it is yours (router, phone hotspot, "
                  "goggles' or DVR WiFi, a laptop), turn its 2.4 GHz off or move it to 5 GHz. If not, move away from "
                  "it: distance helps more than any setting. ELRS hops over the whole band, so a WiFi channel cannot "
                  "be avoided by choosing ELRS channels.",
                  nullptr, int(chs.size()))
            .arg(chs.values().join(QStringLiteral(", ")));
    }
    case Tip::WifiOnTx:
        return tr("<b>ELRS's own WiFi:</b> the TX module (Enable WiFi), the VRx backpack (Enable VRX WiFi) and the "
                  "receiver use 2.4 GHz WiFi for updates. The receiver turns its WiFi on by itself if it gets no link "
                  "for a while (60 s with the default options): power the receiver with the TX already on, and do "
                  "not leave any of them in WiFi mode while flying.");
    case Tip::Hoppers:
        return tr("<b>Other radios:</b> short bursts all over the band: Bluetooth, other radio links or other pilots' "
                  "ELRS. ELRS hops past them; make sure every pilot uses their own binding phrase. If it is your own "
                  "radio, turn it and the receiver off while measuring: your own link is not interference, but it "
                  "hides what else is on the air (it hid two WiFi networks in a test).");
    case Tip::Continuous:
        for (const auto &e : run_.report.other)
            if (e.kind == elrs::Other::Continuous)
                return tr("<b>Continuous signal</b> at %1-%2 MHz (not WiFi): it could be a 2.4 GHz analog video "
                          "transmitter, a wireless camera or a baby monitor. ELRS loses every hop that lands there: "
                          "find it and turn it off, or move away from it.")
                    .arg(e.lo_mhz, 0, 'f', 0)
                    .arg(e.hi_mhz, 0, 'f', 0);
        return {};
    case Tip::Strong:
        for (const auto &e : run_.report.other)
            if (e.kind == elrs::Other::Strong)
                return tr("<b>Very strong signal</b> (%1 dB over the noise) at %2 MHz: something transmits very close "
                          "to the adapter. A transmitter that close can deafen a receiver even outside its own "
                          "channel: keep the receiver's antennas away from the VTX and other radios, and the TX module "
                          "away from phones and routers.")
                    .arg(e.peak_db, 0, 'f', 0)
                    .arg((e.lo_mhz + e.hi_mhz) / 2, 0, 'f', 0);
        return {};
    case Tip::Antennas:
        return tr("<b>Antennas</b> (common practice, not from the ELRS documentation): the receiver's at 90° to each "
                  "other, out of the carbon frame and away from the VTX antenna and the power wires; the TX antenna "
                  "not hidden behind your body.");
    case Tip::Telemetry:
        if (use() == elrs::Use::Racing)
            return tr("<b>Telemetry ratio:</b> the ELRS documentation recommends <b>Race</b> for racing: while armed, "
                      "every packet goes to your sticks (without telemetry there is no Dynamic Power).");
        return tr("<b>Telemetry ratio:</b> <b>Std</b> (it follows the packet rate). Every telemetry packet is one "
                  "your sticks do not get (1:64 = one in 64), so do not raise it in a busy band.");
    case Tip::Band900:
        return tr("<b>Another band:</b> 2.4 GHz is very busy here. If you always fly at this spot, ELRS on 900 MHz "
                  "(868/915) does not share the band with WiFi; with LR1121 hardware, GemX sends on 900 MHz and "
                  "2.4 GHz at once.");
    }
    return {};
}

void ElrsAnalyzer::updateTips() {
    const double t = session_.now();
    QString html, key;
    if (run_.shownVerdict == elrs::Verdict::Unknown) {
        key = session_.running() ? QStringLiteral("wait") : QStringLiteral("idle");
    } else {
        // las del veredicto que se muestra; las demas (WiFi fuerte, emision continua...) siguen kKeepS tras dejar de salir
        elrs::Report shown = run_.report;
        shown.verdict = run_.shownVerdict;
        const std::vector<elrs::Tip> now = elrs::tips_for(shown, region());
        for (const auto tip : now) run_.tipSeen[int(tip)] = t;
        const auto isRate = [](elrs::Tip x) {
            return x == elrs::Tip::RateClean || x == elrs::Tip::RateModerate || x == elrs::Tip::RateHeavy;
        };
        // estas solo dependen del veredicto mostrado y de los ajustes, como la tabla del Lua: sin esperas, para que
        // no la contradigan
        const auto isSetup = [&isRate](elrs::Tip x) {
            return isRate(x) || x == elrs::Tip::Gemini || x == elrs::Tip::DynamicPower;
        };
        std::vector<elrs::Tip> tips;
        // midiendo, lo que lleva kKeepS sin salir se olvida; parado, se queda lo que habia al parar
        if (session_.running())
            for (auto it = run_.tipSeen.begin(); it != run_.tipSeen.end();)
                it = t - it.value() > kKeepS ? run_.tipSeen.erase(it) : std::next(it);
        for (auto it = run_.tipSeen.cbegin(); it != run_.tipSeen.cend(); ++it) {
            const auto tip = static_cast<elrs::Tip>(it.key());
            const bool current = std::find(now.begin(), now.end(), tip) != now.end();
            if (current || !isSetup(tip)) tips.push_back(tip);
        }
        std::sort(tips.begin(), tips.end(), [](elrs::Tip a, elrs::Tip b) { return elrs::tip_order(a) < elrs::tip_order(b); });
        key = QString::number(int(run_.shownVerdict)) + QLatin1Char('|') + QString::number(int(use())) + QLatin1Char('|') +
              QString::number(run_.report.others);
        for (const auto tip : tips) key += QLatin1Char(',') + QString::number(int(tip));
        html = QStringLiteral("<p>%1</p><ul>").arg(
            tr("ELRS hops over all 80 channels in an order set by the binding phrase, and no channel can be left out: "
               "what you can choose is how robust each packet is, the power and where the antennas go."));
        for (const auto tip : tips) {
            const QString text = tipText(tip);
            if (text.isEmpty()) continue;
            html += QStringLiteral("<li style='margin-bottom:6px'>%1%2</li>").arg(text, isRate(tip) ? modeTable() : QString());
        }
        html += QStringLiteral("<li>%1</li>")
                    .arg(tr("<b>About the Lua settings:</b> the script hides the rates your radio cannot use: pick "
                            "another one from the table. The names are for SX1280 modules; LR1121 modules have DK250 "
                            "and DK500 instead of D250 and D500, and no F500 (use 500Hz). Leave the other settings "
                            "as they are: they do not depend on how busy the band is."));
        html += QStringLiteral("</ul><p><small>%1 <a href='https://www.expresslrs.org/info/signal-health/'>Signal health</a>"
                               " · <a href='https://www.expresslrs.org/quick-start/transmitters/lua-howto/'>Lua</a>"
                               " · <a href='https://www.expresslrs.org/software/gemini/'>Gemini</a>"
                               " · <a href='https://www.expresslrs.org/software/dynamic-transmit-power/'>Dynamic Power</a>"
                               "</small></p>")
                    .arg(tr("From the ExpressLRS documentation:"));
    }
    run_.currentTipsKey = key;
    why_->setVisible(!html.isEmpty());  // sin veredicto, que hacer lo dice updateVerdict
    // mismas sugerencias: sus cifras se rehacen como mucho cada kRenderS
    if (html == run_.tipsHtml) return;
    if (key == run_.tipsKey && t - run_.tipsT < kRenderS) return;
    tips_->setHtml(html);
    run_.tipsHtml = html;
    run_.tipsKey = key;
    run_.tipsT = t;
}

