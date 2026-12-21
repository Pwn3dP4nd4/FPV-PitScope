#include "pilot_history.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "screen_shape.h"

namespace {
QString db(float v) { return QStringLiteral("%1 dB").arg(v, 0, 'f', 0); }
}  // namespace

PilotHistoryDialog::PilotHistoryDialog(const QString &name, const QVector<pilotlog::Entry> &mine, QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(tr("History of %1").arg(name));
    const pilotlog::Summary s = pilotlog::summarize(mine);
    auto *v = new QVBoxLayout(this);
    auto *summary = new QLabel(summaryText(s));
    summary->setObjectName(QStringLiteral("pilotSummary"));
    summary->setWordWrap(true);
    v->addWidget(summary);
    auto *channels = new QLabel(channelsText(s));
    channels->setObjectName(QStringLiteral("pilotChannels"));
    channels->setWordWrap(true);
    v->addWidget(channels);
    auto *races = new QTreeWidget;
    races->setObjectName(QStringLiteral("pilotRaces"));
    races->setRootIsDecorated(false);
    races->setSelectionMode(QAbstractItemView::NoSelection);
    races->setHeaderLabels({tr("Date"), tr("Heat"), tr("Channel"), tr("Video quality"), tr("SNR (median / low)"),
                            tr("Dropouts"), tr("Intruders"), tr("Serious"), tr("Warnings")});
    for (const pilotlog::Entry &e : mine) {
        auto *it = new QTreeWidgetItem(races);
        it->setText(0, QLocale().toString(e.when, QLocale::ShortFormat));
        it->setText(1, e.heat);
        it->setText(2, e.channels.join(QStringLiteral(" → ")));
        if (e.neverSeen()) {
            it->setText(3, tr("not seen"));
        } else {
            it->setText(3, db(e.quality));
            it->setText(4, QStringLiteral("%1 / %2").arg(e.snrMed, 0, 'f', 0).arg(db(e.snrLow)));
            it->setText(5, QStringLiteral("%1 %").arg(e.lostPct));
            it->setText(6, QStringLiteral("%1 %").arg(e.intruderPct));
        }
        it->setText(7, QString::number(e.serious));
        it->setText(8, QString::number(e.warnings));
    }
    for (int c = 0; c < races->columnCount(); c++) races->resizeColumnToContents(c);
    v->addWidget(races, 1);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
    resize(parent ? fitIn(QSize(760, 420), pageOf(parent)) : QSize(760, 420));  // en un movil, que quepa
}

QString PilotHistoryDialog::summaryText(const pilotlog::Summary &s) const {
    if (s.races == 0) return tr("No races yet: they are recorded when a race with this pilot in a heat ends.");
    QStringList l{tr("Races: %1").arg(s.races)};
    if (s.races > s.unseen) {
        l << tr("video quality %1 (median)").arg(db(s.quality)) << tr("SNR %1").arg(db(s.snrMed))
          << tr("dropouts %1 %").arg(s.lostPct);
    }
    if (s.unseen > 0) l << tr("not seen in %1").arg(s.unseen);
    l << tr("%1 serious, %2 warnings").arg(s.serious).arg(s.warnings);
    return l.join(QStringLiteral(" · "));
}

QString PilotHistoryDialog::channelsText(const pilotlog::Summary &s) const {
    QStringList l;
    for (const pilotlog::ChannelStat &c : s.channels)
        l << (c.seen > 0 ? tr("%1 (%2, races: %3)").arg(c.channel, db(c.quality)).arg(c.races)
                             : tr("%1 (not seen, races: %2)").arg(c.channel).arg(c.races));
    return l.isEmpty() ? QString() : tr("By channel, best first: %1").arg(l.join(QStringLiteral(", ")));
}
