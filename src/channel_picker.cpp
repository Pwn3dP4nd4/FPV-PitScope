#include "channel_picker.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "channel_names.h"
#include "scan_channels_dialog.h"  // ScanChannelsDialog::bandTitle

namespace {
// Los botones, mas estrechos que los de la hoja del tema (src/theme.cpp, padding 4px 12px): 8 por fila caben en el
// panel de Video (260 px). Marcado, como un boton pulsado de los temas propios (:checked), tambien con el del sistema:
// alli, pulsado, apenas se distinguia
const char kSheet[] = R"(
QPushButton { padding: 3px 0px; min-width: 0px; background: palette(button); border: 1px solid palette(mid);
              border-radius: 4px; }
QPushButton:hover { border-color: palette(highlight); }
QPushButton:checked { background: palette(highlight); color: palette(highlighted-text);
                      border-color: palette(highlight); }
QPushButton:disabled { color: palette(mid); border-color: palette(midlight); }
)";

QPushButton *smallButton(const QString &text, const QString &name) {
    auto *b = new QPushButton(text);
    b->setObjectName(name);
    b->setCheckable(true);
    b->setFocusPolicy(Qt::NoFocus);  // como los de la barra: el teclado es para los atajos de Video
    // del ancho que le toque en su fila: el minimo de un QPushButton (Fusion, unos 80 px) no dejaria caber 8
    b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    return b;
}
}  // namespace

ChannelPicker::ChannelPicker(QWidget *parent) : QWidget(parent) {
    setStyleSheet(QLatin1String(kSheet));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    auto *head = new QHBoxLayout;
    head->setSpacing(2);
    title_ = new QLabel;
    title_->setStyleSheet(QStringLiteral("QLabel{font-weight:bold;}"));
    analog_ = smallButton(QString(), QStringLiteral("manualAnalog"));
    hdzero_ = smallButton(QStringLiteral("HDZero"), QStringLiteral("manualHdzero"));
    for (QPushButton *b : {analog_, hdzero_}) b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    connect(analog_, &QPushButton::clicked, this, [this] { typeClicked(false); });
    connect(hdzero_, &QPushButton::clicked, this, [this] { typeClicked(true); });
    head->addWidget(title_, 1);
    head->addWidget(analog_);
    head->addWidget(hdzero_);
    v->addLayout(head);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(2);
    grid->setVerticalSpacing(2);
    int row = 0;
    for (const char *band = chnames::kBandOrder; *band; ++band, ++row) {
        const QChar b = QLatin1Char(*band);
        auto *label = new QLabel(QString(b));
        label->setStyleSheet(QStringLiteral("QLabel{font-weight:bold;}"));
        label->setToolTip(ScanChannelsDialog::bandTitle(b));
        label->setMinimumWidth(label->fontMetrics().horizontalAdvance(QLatin1Char('W')));
        grid->addWidget(label, row, 0);
        for (int i = 1; i <= 8; i++) {
            const QString name = QString(b) + QString::number(i);
            const double mhz = chnames::channelMHz(name);
            QPushButton *c = smallButton(QString::number(i), QStringLiteral("manual:") + name);
            c->setToolTip(QStringLiteral("%1  %2 MHz").arg(name).arg(mhz, 0, 'f', 0));
            connect(c, &QPushButton::clicked, this, [this, name, mhz] {
                mark(name);
                emit chosen(name, mhz, hdzero_->isChecked());
            });
            channels_.insert(name, c);
            grid->addWidget(c, row, i);
        }
    }
    v->addLayout(grid);
    text_ = new QLabel;
    text_->setObjectName(QStringLiteral("manualChannelText"));
    v->addWidget(text_);
    setHdzero(false);
    mark(QString());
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
        if (QPushButton *c = channels_.value(n)) c->setChecked(true);
    text_->setText(QStringLiteral("%1  %2 MHz").arg(r.label()).arg(mhz, 0, 'f', 0));
}

void ChannelPicker::setHdzero(bool on) {
    analog_->setChecked(!on);
    hdzero_->setChecked(on);
    for (auto it = channels_.cbegin(); it != channels_.cend(); ++it)
        it.value()->setEnabled(!on || chnames::hdzeroChannel(it.key()));
}

void ChannelPicker::mark(const QString &name) {
    marked_ = channels_.contains(name) ? name : QString();
    for (auto it = channels_.cbegin(); it != channels_.cend(); ++it) it.value()->setChecked(it.key() == marked_);
    text_->setText(marked_.isEmpty() ? tr("Pick a band and channel")
                                     : QStringLiteral("%1  %2 MHz").arg(marked_).arg(chnames::channelMHz(marked_), 0,
                                                                                    'f', 0));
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
