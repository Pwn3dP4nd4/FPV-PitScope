#include "scan_channels_dialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScroller>
#include <QVBoxLayout>

#include "analyzer_style.h"  // kHdzColour
#include "channel_names.h"
#include "pinned_channels.h"  // el formato "hdz:R1"
#include "scan_plan.h"
#include "screen_shape.h"
#include "spectrum.h"  // kp::fpv_channels()

namespace {
const QString kHdzPrefix = QStringLiteral("hdz:");

// En un movil, los canales de una banda no caben en una fila (~930 px): su nombre encima y ellos debajo, de tantos en
// tantos. 0: un ordenador, la banda entera en su fila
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

QVector<double> ScanChannelsDialog::hdzeroFrequencies(const QStringList &names) {
    QVector<double> out;
    for (const QString &n : names)
        if (const auto c = pinned::parse(n); c && c->hdzero) out.push_back(c->mhz());
    return out;
}

QVector<double> ScanChannelsDialog::frequencies(const QStringList &names) {
    QVector<double> out;
    for (const auto &c : kp::fpv_channels())
        if (names.contains(QLatin1String(c.name))) out.push_back(c.mhz);
    return out;
}

ScanChannelsDialog::ScanChannelsDialog(const QStringList &selected, QWidget *parent) : QDialog(parent) {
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

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(10);
    QVector<QStringList> bands, hdzero(3);  // HDZero: R, L y el resto (E1, F1, F2, F4), una fila cada uno
    for (const auto &c : kp::fpv_channels()) {
        const QString name = QString::fromLatin1(c.name);
        if (bands.isEmpty() || bands.last().first().at(0) != name.at(0)) bands.push_back({});
        bands.last() << name;
        if (chnames::hdzeroChannel(name))
            hdzero[name.at(0) == QLatin1Char('R') ? 0 : name.at(0) == QLatin1Char('L') ? 1 : 2] << kHdzPrefix + name;
    }
    for (const QStringList &b : bands) addBand(grid, bandTitle(b.first().at(0)), {b}, selected, perRow);
    QCheckBox *hdz = addBand(grid, QStringLiteral("HDZero"), hdzero, selected, perRow);
    hdz->setStyleSheet(QStringLiteral("QCheckBox{font-weight:bold;color:%1;}").arg(kHdzColour.name()));
    hdz->setToolTip(tr("HDZero digital video: each chosen channel gets a scan step centred on it, so its 27 MHz "
                       "signal is seen whole. Analog video on the same channel is found too."));
    v->addLayout(grid);

    summary_ = new QLabel;
    summary_->setWordWrap(perRow > 0);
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

// Una banda: su casilla (marca o quita todas) y la de cada canal, en filas (rows) de hasta 8; en un movil, de perRow
// en perRow bajo su nombre. Las entradas son nombres de canal, "R1" o "hdz:R1"
QCheckBox *ScanChannelsDialog::addBand(QGridLayout *grid, const QString &title, const QVector<QStringList> &rows,
                                       const QStringList &selected, int perRow) {
    Band b;
    b.box = new QCheckBox(title);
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
    int k = 0;
    for (int r = 0; r < rows.size(); r++)
        for (int i = 0; i < rows[r].size(); i++, k++) {
            const QString key = rows[r][i], name = key.mid(key.startsWith(kHdzPrefix) ? kHdzPrefix.size() : 0);
            auto *ch = new QCheckBox(QStringLiteral("%1 %2").arg(name).arg(chnames::channelMHz(name), 0, 'f', 0));
            ch->setProperty("channel", key);
            ch->setChecked(selected.isEmpty() || selected.contains(key));
            connect(ch, &QCheckBox::toggled, this, &ScanChannelsDialog::refresh);
            if (perRow) grid->addWidget(ch, top + 1 + k / perRow, k % perRow);
            else grid->addWidget(ch, top + r, 1 + i);
            b.channels.push_back(ch);
        }
    bands_.push_back(b);
    return b.box;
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
    int total = 0, on = 0;
    for (auto &b : bands_) {
        int n = 0;
        for (auto *ch : b.channels) n += ch->isChecked();
        b.box->setCheckState(n == 0 ? Qt::Unchecked : n == b.channels.size() ? Qt::Checked : Qt::PartiallyChecked);
        total += b.channels.size();
        on += n;
    }
    const QVector<double> mhz = frequencies(selected()), hdz = hdzeroFrequencies(selected());
    const int steps = on == total ? full_scan_steps()
                                  : int(scan_plan_for(std::vector<double>(mhz.begin(), mhz.end()),
                                                      std::vector<double>(hdz.begin(), hdz.end()))
                                            .size());
    summary_->setText(on == total ? tr("All %1 channels: full sweep, %2 steps.").arg(total).arg(steps)
                                  : tr("%1 of %2 channels: %3 of %4 steps.").arg(on).arg(total).arg(steps).arg(full_scan_steps()));
    ok_->setEnabled(on > 0);
}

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
