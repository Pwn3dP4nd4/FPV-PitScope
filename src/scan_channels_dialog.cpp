#include "scan_channels_dialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScroller>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QVBoxLayout>

#include "analyzer_style.h"  // kHdzColour
#include "channel_names.h"
#include "scan_plan.h"
#include "screen_shape.h"
#include "spectrum.h"  // kp::fpv_channels()

namespace {
constexpr int kGap = 12;  // entre los bloques: la explicacion, HDZero, los canales y el resumen

// En un movil, los canales de una banda no caben en una fila (~930 px): su nombre encima y ellos debajo, de tantos en
// tantos. 0: un ordenador, la banda entera en su fila
// Una casilla con el texto de otro color. El estilo pinta la casilla y ella el texto: Kvantum (el del usuario) pinta
// los textos con los colores de su tema y no hace caso ni de la paleta ni de una hoja de estilo; con hoja de estilo,
// ademas, en Fusion la casilla salia mas clara que las de al lado
class ColourBox : public QCheckBox {
public:
    using QCheckBox::QCheckBox;
    void setTextColour(const QColor &c) {
        if (c == colour_) return;
        colour_ = c;
        update();
    }

protected:
    void paintEvent(QPaintEvent *e) override {
        if (!colour_.isValid()) return QCheckBox::paintEvent(e);
        QStylePainter p(this);
        QStyleOptionButton opt;
        initStyleOption(&opt);
        const QString text = opt.text;
        opt.text.clear();
        p.drawControl(QStyle::CE_CheckBox, opt);
        opt.text = text;
        p.setPen(colour_);
        p.drawText(style()->subElementRect(QStyle::SE_CheckBoxContents, &opt, this),
                   Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic, text);
    }

private:
    QColor colour_;
};

int channelsPerRow(const QWidget *parent) {
    switch (parent ? screenShape(pageOf(parent)) : ScreenShape::Desktop) {
        case ScreenShape::Portrait: return 3;
        case ScreenShape::Landscape: return 4;
        case ScreenShape::Desktop: break;
    }
    return 0;
}
}  // namespace

QString ScanChannelsDialog::bandTitle(QChar b) {
    switch (b.toLatin1()) {
        case 'A': return QStringLiteral("A  Boscam A");
        case 'B': return QStringLiteral("B  Boscam B");
        case 'E': return QStringLiteral("E  Boscam E");
        case 'F': return QStringLiteral("F  Fatshark");
        case 'R': return QStringLiteral("R  Raceband");
        case 'L': return ScanChannelsDialog::tr("L  Low band");
        default: return QString(b);
    }
}

QVector<double> ScanChannelsDialog::hdzeroFrequencies(const QStringList &names, bool hdzero) {
    QVector<double> out;
    for (const auto &c : kp::fpv_channels())  // todos: el plan completo ya lo ve, uniendo las mitades de dos pasos
        if (hdzero && names.contains(QLatin1String(c.name)) && chnames::hdzeroChannel(QLatin1String(c.name)))
            out.push_back(c.mhz);
    return out;
}

QVector<double> ScanChannelsDialog::frequencies(const QStringList &names) {
    QVector<double> out;
    for (const auto &c : kp::fpv_channels())
        if (names.contains(QLatin1String(c.name))) out.push_back(c.mhz);
    return out;
}

ScanChannelsDialog::ScanChannelsDialog(const QStringList &selected, bool hdzero, QWidget *parent) : QDialog(parent) {
    setWindowTitle(tr("Channels to scan"));
    const int perRow = channelsPerRow(parent);
    auto *outer = new QVBoxLayout(this);
    auto *v = outer;
    if (perRow) {  // lo que no cabe se desplaza, con los botones siempre a la vista
        auto *content = new QWidget;
        v = new QVBoxLayout(content);
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(content);
        QScroller::grabGesture(scroll->viewport(), QScroller::TouchGesture);
        outer->addWidget(scroll, 1);
    }
    auto *intro = new QLabel(tr("Scan only the channels your VTX may be on: every 20 MHz step skipped saves "
                                "about a second. With every channel selected the full range is swept, "
                                "including non-standard frequencies."));
    intro->setWordWrap(true);
    v->addWidget(intro);
    v->addSpacing(kGap);

    auto *hdz = new ColourBox(tr("Also look for HDZero"));
    hdzero_ = hdz;
    hdzero_->setObjectName(QStringLiteral("scanHdzero"));
    hdzero_->setChecked(hdzero);
    QFont bold = hdzero_->font();
    bold.setBold(true);
    hdzero_->setFont(bold);
    hdz->setTextColour(kHdzColour);
    hdzero_->setToolTip(tr("HDZero can only be on the channels in this colour (R, L, E1, F1, F2, F4): on those both "
                           "analog and HDZero are looked for, with a scan step centred on each channel so its 27 MHz "
                           "signal is seen whole."));
    connect(hdzero_, &QCheckBox::toggled, this, &ScanChannelsDialog::refresh);
    hint_ = new QLabel;  // que significa el morado, sin tener que pasar el raton
    hint_->setObjectName(QStringLiteral("scanHdzeroHint"));
    hint_->setWordWrap(true);
    hint_->setTextFormat(Qt::RichText);
    auto *block = new QVBoxLayout;  // la casilla y su leyenda, juntas
    block->setSpacing(2);
    block->addWidget(hdzero_);
    // debajo de la casilla, alineada con su texto
    QStyleOptionButton opt;
    opt.initFrom(hdzero_);
    hint_->setContentsMargins(style()->subElementRect(QStyle::SE_CheckBoxContents, &opt, hdzero_).left(), 0, 0, 0);
    block->addWidget(hint_);
    v->addLayout(block);
    v->addSpacing(kGap);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(6);
    QVector<QStringList> bands;
    for (const auto &c : kp::fpv_channels()) {
        const QString name = QString::fromLatin1(c.name);
        if (bands.isEmpty() || bands.last().first().at(0) != name.at(0)) bands.push_back({});
        bands.last() << name;
    }
    for (const QStringList &b : bands) addBand(grid, b, selected, perRow);
    v->addLayout(grid);

    summary_ = new QLabel;
    summary_->setWordWrap(perRow > 0);
    outer->addSpacing(kGap / 2);
    outer->addWidget(summary_);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box->addButton(tr("All"), QDialogButtonBox::ResetRole), &QPushButton::clicked, this, [this] { setAll(true); });
    connect(box->addButton(tr("None"), QDialogButtonBox::ResetRole), &QPushButton::clicked, this, [this] { setAll(false); });
    ok_ = box->button(QDialogButtonBox::Ok);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(box);
    refresh();
    if (perRow) placeDialog(this, parent, sizeHint());  // a pantalla completa
}

// Una banda: su casilla (marca o quita todas) y la de cada canal, en su fila; en un movil, de perRow en perRow bajo
// su nombre
void ScanChannelsDialog::addBand(QGridLayout *grid, const QStringList &names, const QStringList &selected,
                                 int perRow) {
    Band b;
    b.box = new QCheckBox(bandTitle(names.first().at(0)));
    b.box->setStyleSheet(QStringLiteral("QCheckBox{font-weight:bold;}"));
    const int index = int(bands_.size());
    connect(b.box, &QCheckBox::clicked, this, [this, index] {
        bool all = true;
        for (auto *ch : bands_[index].channels) all = all && ch->isChecked();
        for (auto *ch : bands_[index].channels) ch->setChecked(!all);
        refresh();
    });
    const int top = grid->rowCount();
    if (perRow) grid->addWidget(b.box, top, 0, 1, perRow);
    else grid->addWidget(b.box, top, 0);
    for (int k = 0; k < names.size(); k++) {
        auto *ch = new ColourBox(QStringLiteral("%1 %2").arg(names[k]).arg(chnames::channelMHz(names[k]), 0, 'f', 0));
        ch->setProperty("channel", names[k]);
        ch->setChecked(selected.isEmpty() || selected.contains(names[k]));
        connect(ch, &QCheckBox::toggled, this, &ScanChannelsDialog::refresh);
        if (perRow) grid->addWidget(ch, top + 1 + k / perRow, k % perRow);
        else grid->addWidget(ch, top, 1 + k);
        b.channels.push_back(ch);
    }
    bands_.push_back(b);
}

// buscando HDZero, sus canales de su color: en ellos se busca analogico y HDZero. La leyenda lo dice
void ScanChannelsDialog::markHdzero() {
    const QString purple = QStringLiteral("<span style=\"color:%1\">").arg(kHdzColour.name());
    // en gris, que se lea como nota de la casilla (por el texto: Kvantum no hace caso de la paleta)
    const QString text = hdzero_->isChecked()
                             ? tr("On the channels in %1purple</span> both analog and HDZero are looked for.")
                             : tr("Only analog. Tick it and the channels HDZero can be on turn %1purple</span>.");
    const QColor fg = palette().color(QPalette::WindowText), bg = palette().color(QPalette::Window);
    const QColor grey((fg.red() * 6 + bg.red() * 4) / 10, (fg.green() * 6 + bg.green() * 4) / 10,
                      (fg.blue() * 6 + bg.blue() * 4) / 10);  // entre el texto y el fondo, en claro y en oscuro
    hint_->setText(QStringLiteral("<span style=\"color:%1\">%2</span>").arg(grey.name(), text.arg(purple)));
    for (auto &b : bands_)
        for (auto *ch : b.channels) {
            const QString name = ch->property("channel").toString();
            const bool both = hdzero_->isChecked() && chnames::hdzeroChannel(name);
            if (ch->property("both").toBool() == both && ch->property("both").isValid()) continue;
            ch->setProperty("both", both);
            static_cast<ColourBox *>(ch)->setTextColour(both ? kHdzColour : QColor());
            ch->setToolTip(both ? tr("%1: analog and HDZero").arg(name) : QString());
        }
}

void ScanChannelsDialog::setAll(bool on) {
    for (auto &b : bands_)
        for (auto *ch : b.channels) {
            const QSignalBlocker block(ch);
            ch->setChecked(on);
        }
    refresh();
}

void ScanChannelsDialog::refresh() {
    markHdzero();
    int total = 0, on = 0;
    for (auto &b : bands_) {
        int n = 0;
        for (auto *ch : b.channels) n += ch->isChecked();
        b.box->setCheckState(n == 0 ? Qt::Unchecked : n == b.channels.size() ? Qt::Checked : Qt::PartiallyChecked);
        total += b.channels.size();
        on += n;
    }
    const QVector<double> mhz = frequencies(selected()), hdz = hdzeroFrequencies(selected(), hdzero());
    const int steps = on == total ? full_scan_steps()
                                  : int(scan_plan_for(std::vector<double>(mhz.begin(), mhz.end()),
                                                      std::vector<double>(hdz.begin(), hdz.end()))
                                            .size());
    summary_->setText(on == total ? tr("All %1 channels: full sweep, %2 steps.").arg(total).arg(steps)
                                  : tr("%1 of %2 channels: %3 of %4 steps.").arg(on).arg(total).arg(steps).arg(full_scan_steps()));
    ok_->setEnabled(on > 0);
}

bool ScanChannelsDialog::hdzero() const { return hdzero_->isChecked(); }

QStringList ScanChannelsDialog::selected() const {
    QStringList out;
    bool all = true;
    for (const auto &b : bands_)
        for (auto *ch : b.channels) {
            if (ch->isChecked()) out << ch->property("channel").toString();
            else all = false;
        }
    return all ? QStringList() : out;
}
