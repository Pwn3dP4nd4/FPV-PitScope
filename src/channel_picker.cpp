#include "channel_picker.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDrag>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <functional>

#include "analyzer_style.h"  // kAnalogColour, kHdzColour, withAlpha
#include "channel_names.h"
#include "scan_channels_dialog.h"  // ScanChannelsDialog::bandTitle

namespace {
constexpr int kPad = 8;     // dentro de la tarjeta, como las de los pilotos
constexpr int kRadius = 6;  // las esquinas de la tarjeta, como las de los pilotos (src/pilot_delegate.cpp)
// las de todo lo de dentro (canales, Analogico | HDZero, pestanas), las de los botones del tema (src/theme.cpp):
// una sola forma, sin mezclar pastillas con cuadrados
constexpr int kCorner = 5;

// el color del tipo, como en el analizador: analogico azul, HDZero morado
QColor typeColour(bool hdzero) { return hdzero ? kHdzColour : kAnalogColour; }

// Un canal: su numero y, debajo y mas pequeno, sus MHz. Pintado a mano: un QPushButton no lleva dos tamanos de letra,
// y 8 por fila no caben con su ancho minimo (Fusion, unos 80 px) ni con el relleno de la hoja del tema (src/theme.cpp)
// Arrastrandolo, lleva su clave (mimeKey, que da el picker: depende del tipo elegido) a la lista de pilotos.
class ChannelCell : public QAbstractButton {
public:
    std::function<QString()> mimeKey;
    ChannelCell(const QString &number, double mhz) : mhz_(QString::number(mhz, 'f', 0)) {
        setText(number);
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);  // como los de la barra: el teclado es para los atajos de Video
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);  // repinta al entrar y salir el raton
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);  // del ancho que le toque en su fila
    }
    void setCompact(bool on) {
        compact_ = on;
        updateGeometry();
        update();
    }
    void setAccent(const QColor &c) {
        accent_ = c;
        update();
    }
    QSize sizeHint() const override {
        const int mhz = compact_ ? 2 : QFontMetrics(mhzFont()).height();
        return QSize(28, QFontMetrics(numberFont()).height() + mhz + 4);
    }
    QSize minimumSizeHint() const override { return QSize(18, sizeHint().height()); }

protected:
    void mousePressEvent(QMouseEvent *e) override {
        pressAt_ = e->position().toPoint();
        QAbstractButton::mousePressEvent(e);
    }
    // arrastrar mas alla de la distancia del sistema: el canal sale con el raton y no se pulsa
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!(e->buttons() & Qt::LeftButton) || !mimeKey ||
            (e->position().toPoint() - pressAt_).manhattanLength() < QApplication::startDragDistance()) {
            QAbstractButton::mouseMoveEvent(e);
            return;
        }
        setDown(false);
        auto *drag = new QDrag(this);
        auto *mime = new QMimeData;
        mime->setData(QLatin1String(ChannelPicker::kMime), mimeKey().toUtf8());
        drag->setMimeData(mime);
        drag->setPixmap(grab());
        drag->setHotSpot(pressAt_);
        drag->exec(Qt::CopyAction);
    }
    void paintEvent(QPaintEvent *) override {
        const QPalette &pal = palette();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor fill = Qt::transparent, edge = withAlpha(pal.color(QPalette::Mid), 160);
        QColor ink = pal.color(QPalette::Text), small = pal.color(QPalette::PlaceholderText);
        if (!isEnabled()) {  // un canal que HDZero no usa: solo el numero, apagado
            edge = Qt::transparent;
            ink = small = withAlpha(pal.color(QPalette::Text), 70);
        } else if (isChecked()) {
            fill = edge = accent_;
            ink = small = Qt::white;
        } else {
            fill = pal.color(QPalette::Base);
            if (underMouse()) edge = accent_, fill = withAlpha(accent_, 30);
        }
        p.setPen(QPen(edge, 1));
        p.setBrush(fill);
        p.drawRoundedRect(box, kCorner, kCorner);
        const QFont nf = numberFont(), mf = mhzFont();
        const int nh = QFontMetrics(nf).height(), mh = QFontMetrics(mf).height();
        const bool withMhz = isEnabled() && !compact_;
        const int top = (height() - nh - (withMhz ? mh : 0)) / 2;
        p.setFont(nf);
        p.setPen(ink);
        p.drawText(QRect(0, top, width(), nh), Qt::AlignCenter, text());
        if (!withMhz) return;
        p.setFont(mf);
        p.setPen(small);
        p.drawText(QRect(0, top + nh - 1, width(), mh), Qt::AlignCenter, mhz_);
    }

private:
    QFont numberFont() const {
        QFont f = font();
        f.setBold(true);
        return f;
    }
    QFont mhzFont() const {
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 0.72);
        return f;
    }
    QString mhz_;
    QPoint pressAt_;
    bool compact_ = false;
    QColor accent_ = kAnalogColour;
};

// Analogico | HDZero: un control partido en dos, el lado elegido con el color de su tipo
QString segmentSheet() {
    const auto side = [](const char *name, bool hdzero, const char *corners) {
        return QStringLiteral("QPushButton#%1 { %2 } QPushButton#%1:checked { background: %3; color: white;"
                              " border-color: %3; }")
            .arg(QLatin1String(name), QString::fromLatin1(corners).arg(kCorner), typeColour(hdzero).name());
    };
    return QStringLiteral("QPushButton { padding: 2px 10px; min-width: 0px; background: palette(base);"
                          " border: 1px solid palette(mid); }"
                          "QPushButton:hover:!checked { border-color: palette(highlight); }") +
           side("manualAnalog", false, "border-top-left-radius: %1px; border-bottom-left-radius: %1px;"
                                       " border-right: none;") +
           side("manualHdzero", true, "border-top-right-radius: %1px; border-bottom-right-radius: %1px;");
}

// las pestanas de las bandas (un movil): la elegida con el color de seleccion
const char kTabSheet[] = "QPushButton { padding: 2px 0px; min-width: 0px; background: transparent; border: none;"
                         " border-radius: %1px; font-weight: bold; }"
                         "QPushButton:checked { background: palette(highlight); color: palette(highlighted-text); }";

QPushButton *segment(const QString &name) {
    auto *b = new QPushButton;
    b->setObjectName(name);
    b->setCheckable(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}
}  // namespace

ChannelPicker::ChannelPicker(QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(kPad, kPad - 2, kPad, kPad - 2);
    v->setSpacing(6);
    auto *head = new QHBoxLayout;
    head->setSpacing(0);
    title_ = new QLabel;
    QFont bold = title_->font();
    bold.setBold(true);
    title_->setFont(bold);
    analog_ = segment(QStringLiteral("manualAnalog"));
    hdzero_ = segment(QStringLiteral("manualHdzero"));
    hdzero_->setText(QStringLiteral("HDZero"));
    const QString sheet = segmentSheet();
    for (QPushButton *b : {analog_, hdzero_}) b->setStyleSheet(sheet);
    connect(analog_, &QPushButton::clicked, this, [this] { typeClicked(false); });
    connect(hdzero_, &QPushButton::clicked, this, [this] { typeClicked(true); });
    head->addWidget(title_, 1);
    head->addWidget(analog_);
    head->addWidget(hdzero_);
    v->addLayout(head);

    bandTabs_ = new QWidget;
    auto *tabs = new QHBoxLayout(bandTabs_);
    tabs->setContentsMargins(0, 0, 0, 0);
    tabs->setSpacing(2);
    for (const char *band = chnames::kBandOrder; *band; ++band) {
        const QChar b = QLatin1Char(*band);
        QPushButton *t = segment(QStringLiteral("manualBand:") + b);
        t->setText(QString(b));
        t->setToolTip(ScanChannelsDialog::bandTitle(b));
        t->setStyleSheet(QString::fromLatin1(kTabSheet).arg(kCorner));
        t->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(t, &QPushButton::clicked, this, [this, b] { showBand(b); });
        bands_.insert(b, t);
        tabs->addWidget(t);
    }
    bandTabs_->hide();
    v->addWidget(bandTabs_);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(3);
    grid->setVerticalSpacing(3);
    int row = 0;
    for (const char *band = chnames::kBandOrder; *band; ++band, ++row) {
        const QChar b = QLatin1Char(*band);
        auto *label = new QLabel(QString(b));
        label->setFont(bold);
        label->setForegroundRole(QPalette::PlaceholderText);
        label->setToolTip(ScanChannelsDialog::bandTitle(b));
        label->setMinimumWidth(label->fontMetrics().horizontalAdvance(QLatin1Char('W')));
        grid->addWidget(label, row, 0);
        bandLabels_ << label;
        for (int i = 1; i <= 8; i++) {
            const QString name = QString(b) + QString::number(i);
            const double mhz = chnames::channelMHz(name);
            auto *c = new ChannelCell(QString::number(i), mhz);
            c->setObjectName(QStringLiteral("manual:") + name);
            c->setToolTip(QStringLiteral("%1  %2 MHz").arg(name).arg(mhz, 0, 'f', 0));
            connect(c, &QAbstractButton::clicked, this, [this, name, mhz] {
                mark(name);
                emit chosen(name, mhz, hdzero_->isChecked());
            });
            c->mimeKey = [this, name] { return pinned::Channel{name, hdzero_->isChecked()}.key(); };
            c->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(c, &QWidget::customContextMenuRequested, this,
                    [this, c, name](const QPoint &pos) { showMenu(name, c->mapToGlobal(pos)); });
            channels_.insert(name, c);
            grid->addWidget(c, row, i);
        }
    }
    v->addLayout(grid);
    text_ = new QLabel;
    text_->setObjectName(QStringLiteral("manualChannelText"));
    text_->setTextFormat(Qt::RichText);
    v->addWidget(text_);
    setHdzero(false);
    mark(QString());
}

void ChannelPicker::paintEvent(QPaintEvent *) {
    const QPalette &pal = palette();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
    p.fillPath(path, pal.color(QPalette::AlternateBase));
    p.setPen(QPen(pal.color(QPalette::Mid), 1));
    p.drawPath(path);
}

void ChannelPicker::retranslate() {
    title_->setText(tr("Channel"));
    analog_->setText(tr("Analog"));
    analog_->setToolTip(tr("Analog video: every channel"));
    hdzero_->setToolTip(tr("HDZero digital video: its channels only (R, L, E1, F1, F2, F4). It needs 40 MS/s on a "
                           "USB 3 port."));
    mark(marked_);  // el texto de debajo
}

void ChannelPicker::setWatching(double mhz, bool hdzero) {
    if (mhz == watchingMHz_ && hdzero == watchingHdz_) return;
    watchingMHz_ = mhz;
    watchingHdz_ = hdzero;
    if (mhz <= 0) {
        mark(QString());
        return;
    }
    setHdzero(hdzero);
    const chnames::Resolved r = chnames::resolve(mhz, hdzero ? VideoSystem::HDZero : VideoSystem::Analog);
    if (!r.ambiguous()) {
        mark(r.name);
        return;
    }
    // entre varios canales (R4/A6/B3, como la lista y el OSD): marcados todos, ninguno elegido
    mark(QString());
    for (const QString &n : r.alternatives)
        if (QAbstractButton *c = channels_.value(n)) c->setChecked(true);
    showBand(r.alternatives.value(0, QStringLiteral("R")).at(0));
    showText(r.label(), mhz);
}

void ChannelPicker::setCompact(bool on) {
    compact_ = on;
    for (QAbstractButton *c : std::as_const(channels_)) static_cast<ChannelCell *>(c)->setCompact(on);
    for (QLabel *l : std::as_const(bandLabels_)) l->setVisible(!on);
    bandTabs_->setVisible(on);
    showBand(band_);
}

void ChannelPicker::showBand(QChar band) {
    band_ = band;
    for (auto it = bands_.cbegin(); it != bands_.cend(); ++it) it.value()->setChecked(it.key() == band);
    for (auto it = channels_.cbegin(); it != channels_.cend(); ++it)
        it.value()->setVisible(!compact_ || it.key().at(0) == band);
}

void ChannelPicker::setHdzero(bool on) {
    analog_->setChecked(!on);
    hdzero_->setChecked(on);
    for (auto it = channels_.cbegin(); it != channels_.cend(); ++it) {
        it.value()->setEnabled(!on || chnames::hdzeroChannel(it.key()));
        static_cast<ChannelCell *>(it.value())->setAccent(typeColour(on));
    }
    mark(marked_);  // el texto dice el tipo
}

void ChannelPicker::mark(const QString &name) {
    marked_ = channels_.contains(name) ? name : QString();
    for (auto it = channels_.cbegin(); it != channels_.cend(); ++it) it.value()->setChecked(it.key() == marked_);
    showText(marked_, chnames::channelMHz(marked_));
    if (!marked_.isEmpty()) showBand(marked_.at(0));  // en un movil, la pestana del canal que se ve
}

void ChannelPicker::showText(const QString &channels, double mhz) {
    const QPalette &pal = palette();
    if (channels.isEmpty()) {
        text_->setText(QStringLiteral("<span style='color:%1'>%2</span>")
                           .arg(pal.color(QPalette::PlaceholderText).name(), tr("Pick a band and channel")));
        return;
    }
    const bool hdz = hdzero_->isChecked();
    text_->setText(QStringLiteral("<b>%1</b>&nbsp;&nbsp;%2 MHz&nbsp;&nbsp;<span style='color:%3'>%4</span>")
                       .arg(channels)
                       .arg(mhz, 0, 'f', 0)
                       .arg(typeColour(hdz).name(), hdz ? QStringLiteral("HDZero") : tr("Analog")));
}

void ChannelPicker::showMenu(const QString &name, const QPoint &globalPos) {
    const pinned::Channel ch{name, hdzero_->isChecked()};
    const QString what = ch.hdzero ? name + QStringLiteral(" HDZero") : name;
    auto *menu = new QMenu(this);  // popup() y no exec(): en la web (Qt wasm de un hilo) exec() para la app
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction *a = menu->addAction(pinned::contains(pinned_, ch) ? tr("Unpin %1 from the list").arg(what)
                                                              : tr("Pin %1 to the list").arg(what));
    a->setObjectName(QStringLiteral("pinChannel"));
    connect(a, &QAction::triggered, this, [this, ch] { emit pinToggled(ch); });
    menu->popup(globalPos);
}

// otro tipo: viendo un canal que lo admite, se ve otra vez en el mismo canal con ese tipo
void ChannelPicker::typeClicked(bool hdzero) {
    setHdzero(hdzero);
    if (marked_.isEmpty()) return;
    if (hdzero && !chnames::hdzeroChannel(marked_)) {
        mark(QString());
        return;
    }
    emit chosen(marked_, chnames::channelMHz(marked_), hdzero);
}
