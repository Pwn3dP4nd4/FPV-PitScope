#include "heats_dialog.h"

#include <algorithm>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include "analyzer_style.h"
#include "channel_advisor.h"
#include "icons.h"
#include "screen_shape.h"
#include "pilot_history.h"
#include "rotorhazard.h"
#ifndef Q_OS_WASM
#include "rotorhazard_link.h"
#endif

namespace {
// "R3", "R3 HDZero": como en el resto de la app
QString channelText(const QString &pin) {
    return pin.startsWith(QLatin1String("hdz:")) ? pin.mid(4) + QStringLiteral(" HDZero") : pin;
}
heats::Slot slotOf(const QString &pilotId, const QString &pin) {
    const bool hdz = pin.startsWith(QLatin1String("hdz:"));
    return {pilotId, hdz ? pin.mid(4) : pin, hdz};
}
QPushButton *button(const char *name, QWidget *parent) {
    auto *b = new QPushButton(parent);
    b->setObjectName(QString::fromLatin1(name));
    b->setAutoDefault(false);  // Intro acaba de editar un nombre, no cierra la ventana
    return b;
}
}  // namespace

HeatsDialog::HeatsDialog(const heats::Roster &r, const pilotlog::Log &log, QWidget *parent)
    : QDialog(parent), roster_(r), log_(log) {
    setWindowTitle(tr("Pilots and heats"));
    // Raceband primero (la mas usada en carrera), luego las demas; HDZero al final
    for (const char *b : {"R", "F", "A", "B", "E", "L"})
        for (const auto &c : advisor::analog_channels(b)) channels_ << QString::fromStdString(c.name);
    for (const auto &c : advisor::hdzero_channels("RFABEL")) channels_ << QStringLiteral("hdz:") + QString::fromStdString(c.name);
    // en un movil en vertical (en la web la ventana es la pagina) no caben al lado: las mangas, debajo
    portrait_ = parent && screenShape(pageOf(parent)) == ScreenShape::Portrait;
    auto *v = new QVBoxLayout(this);
    auto *h = new QBoxLayout(portrait_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    h->addWidget(buildPilots(), 1);
    h->addWidget(buildHeats(), 2);
    v->addLayout(h, 1);
    v->addWidget(buildRotorHazard());
    error_ = new QLabel;
    error_->setObjectName(QStringLiteral("heatsError"));
    error_->setStyleSheet(QStringLiteral("color:#d9534f;"));
    error_->setWordWrap(true);
    v->addWidget(error_);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->setObjectName(QStringLiteral("heatsButtons"));
    connect(box, &QDialogButtonBox::accepted, this, &HeatsDialog::tryAccept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
    showPilots();
    showHeats();
    placeDialog(this, parent, QSize(640, 460));  // en un movil, a pantalla completa
}

QWidget *HeatsDialog::buildPilots() {
    auto *g = new QGroupBox(tr("Pilots"));
    auto *v = new QVBoxLayout(g);
    pilots_ = new QListWidget;
    pilots_->setObjectName(QStringLiteral("pilots"));
    pilots_->setToolTip(tr("Double-click a name to change it."));
    connect(pilots_, &QListWidget::itemChanged, this, &HeatsDialog::pilotEdited);
    v->addWidget(pilots_, 1);
    auto *row = buttonRow();
    auto *add = button("addPilot", g);
    add->setText(tr("Add"));
    connect(add, &QPushButton::clicked, this, [this] {
        say(QString());
        heats::addPilot(roster_, tr("Pilot %1").arg(roster_.pilots.size() + 1));
        showPilots();
        pilots_->setCurrentRow(pilots_->count() - 1);
        pilots_->editItem(pilots_->currentItem());
        showLineup();
    });
    removePilot_ = button("removePilot", g);
    removePilot_->setText(tr("Remove"));
    connect(removePilot_, &QPushButton::clicked, this, [this] {
        if (const QListWidgetItem *it = pilots_->currentItem()) heats::removePilot(roster_, it->data(Qt::UserRole).toString());
        showPilots();
        showLineup();
    });
    row->addWidget(add);
    row->addWidget(removePilot_);
    if (!portrait_) row->addStretch(1);
    v->addLayout(row);
    pilotHistory_ = button("pilotHistory", g);
    pilotHistory_->setText(tr("History..."));
    pilotHistory_->setToolTip(tr("How the chosen pilot has done in each race."));
    connect(pilotHistory_, &QPushButton::clicked, this, [this] {
        const QListWidgetItem *it = pilots_->currentItem();
        if (!it) return;
        // sin exec(): en la web (Qt wasm, un solo hilo) no se puede bloquear y la app se para
        auto *d = new PilotHistoryDialog(it->text(), log_.of(it->data(Qt::UserRole).toString()), this);
        d->setAttribute(Qt::WA_DeleteOnClose);
        d->open();
    });
    connect(pilots_, &QListWidget::currentRowChanged, this,
            [this](int row) { pilotHistory_->setEnabled(row >= 0); });
    v->addWidget(pilotHistory_, 0, Qt::AlignLeft);
    return g;
}

QWidget *HeatsDialog::buildHeats() {
    auto *g = new QGroupBox(tr("Heats"));
    auto *v = new QVBoxLayout(g);
    heats_ = new QListWidget;
    heats_->setObjectName(QStringLiteral("heats"));
    heats_->setToolTip(tr("Double-click a name to change it."));
    heats_->setMaximumHeight(90);  // la manga elegida, debajo, necesita mas sitio
    connect(heats_, &QListWidget::itemChanged, this, &HeatsDialog::heatEdited);
    connect(heats_, &QListWidget::currentRowChanged, this, [this] {
        say(QString());
        showLineup();
    });
    v->addWidget(heats_);
    auto *row = buttonRow();
    auto *add = button("addHeat", g);
    add->setText(tr("New heat"));
    connect(add, &QPushButton::clicked, this, [this] {
        heats::addHeat(roster_, tr("Heat %1").arg(roster_.heats.size() + 1));
        showHeats();
        heats_->setCurrentRow(heats_->count() - 1);
    });
    removeHeat_ = button("removeHeat", g);
    removeHeat_->setText(tr("Remove heat"));
    connect(removeHeat_, &QPushButton::clicked, this, [this] {
        heats::removeHeat(roster_, currentHeat());
        showHeats();
    });
    row->addWidget(add);
    row->addWidget(removeHeat_);
    if (!portrait_) row->addStretch(1);
    v->addLayout(row);

    lineup_ = new QTableWidget(0, 2);
    lineup_->setObjectName(QStringLiteral("lineup"));
    lineup_->setHorizontalHeaderLabels({tr("Pilot"), tr("Channel")});
    lineup_->horizontalHeader()->setStretchLastSection(true);
    lineup_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    lineup_->verticalHeader()->setVisible(false);
    lineup_->setSelectionBehavior(QAbstractItemView::SelectRows);
    lineup_->setSelectionMode(QAbstractItemView::SingleSelection);
    v->addWidget(lineup_, 1);
    auto *row2 = buttonRow();
    addToHeat_ = button("addToHeat", g);
    addToHeat_->setText(tr("Add pilot to heat"));
    connect(addToHeat_, &QPushButton::clicked, this, &HeatsDialog::addToHeat);
    removeFromHeat_ = button("removeFromHeat", g);
    removeFromHeat_->setText(tr("Remove from heat"));
    connect(removeFromHeat_, &QPushButton::clicked, this, [this] {
        const heats::Heat *h = heats::heat(roster_, currentHeat());
        const int r = lineup_->currentRow();
        if (h && r >= 0 && r < h->lineup.size()) heats::unassign(roster_, h->id, h->lineup[r].pilotId);
        showLineup();
    });
    row2->addWidget(addToHeat_);
    row2->addWidget(removeFromHeat_);
    if (!portrait_) row2->addStretch(1);
    v->addLayout(row2);
    return g;
}

void HeatsDialog::showPilots() {
    const QSignalBlocker block(pilots_);
    const int keep = pilots_->currentRow();
    pilots_->clear();
    for (const heats::Pilot &p : roster_.pilots) {
        auto *it = new QListWidgetItem(p.name, pilots_);
        it->setData(Qt::UserRole, p.id);
        it->setFlags(it->flags() | Qt::ItemIsEditable);
    }
    pilots_->setCurrentRow(std::min(std::max(keep, 0), pilots_->count() - 1));  // al abrir, el primero
    removePilot_->setEnabled(pilots_->count() > 0);
    pilotHistory_->setEnabled(pilots_->currentRow() >= 0);
}

void HeatsDialog::showHeats() {
    {
        const QSignalBlocker block(heats_);
        const int keep = heats_->currentRow();
        heats_->clear();
        for (const heats::Heat &h : roster_.heats) {
            auto *it = new QListWidgetItem(h.name, heats_);
            it->setData(Qt::UserRole, h.id);
            it->setFlags(it->flags() | Qt::ItemIsEditable);
        }
        heats_->setCurrentRow(std::max(0, std::min(keep, heats_->count() - 1)));
    }
    removeHeat_->setEnabled(heats_->count() > 0);
    showLineup();
}

void HeatsDialog::showLineup() {
    const heats::Heat *h = heats::heat(roster_, currentHeat());
    lineup_->setRowCount(0);
    const int n = h ? int(h->lineup.size()) : 0;
    lineup_->setRowCount(n);
    for (int r = 0; r < n; r++) {
        const heats::Slot s = h->lineup[r];
        auto *who = new QComboBox;
        for (const heats::Pilot &p : roster_.pilots) who->addItem(p.name, p.id);
        who->setCurrentIndex(who->findData(s.pilotId));
        auto *ch = new QComboBox;
        for (const QString &pin : channels_) ch->addItem(channelText(pin), pin);
        ch->setCurrentIndex(ch->findData(heats::pinOf(s)));
        lineup_->setCellWidget(r, 0, who);
        lineup_->setCellWidget(r, 1, ch);
        connect(who, &QComboBox::currentIndexChanged, this, [this, r, who, ch] {
            slotChanged(r, who->currentData().toString(), ch->currentData().toString());
        });
        connect(ch, &QComboBox::currentIndexChanged, this, [this, r, who, ch] {
            slotChanged(r, who->currentData().toString(), ch->currentData().toString());
        });
    }
    const bool someoneOut = h && h->lineup.size() < roster_.pilots.size();
    addToHeat_->setEnabled(someoneOut);
    addToHeat_->setToolTip(h && !someoneOut ? tr("Every pilot is already in this heat: add pilots on the left.")
                                            : QString());
    removeFromHeat_->setEnabled(n > 0);
}

void HeatsDialog::pilotEdited(QListWidgetItem *it) {
    const QString id = it->data(Qt::UserRole).toString();
    heats::renamePilot(roster_, id, it->text());
    const QSignalBlocker block(pilots_);
    if (const heats::Pilot *p = heats::pilot(roster_, id)) it->setText(p->name);  // sin espacios, o el de antes
    showLineup();
}

void HeatsDialog::heatEdited(QListWidgetItem *it) {
    const QString id = it->data(Qt::UserRole).toString();
    heats::renameHeat(roster_, id, it->text());
    const QSignalBlocker block(heats_);
    if (const heats::Heat *h = heats::heat(roster_, id)) it->setText(h->name);
}

void HeatsDialog::addToHeat() {
    const heats::Heat *h = heats::heat(roster_, currentHeat());
    if (!h) return;
    for (const heats::Pilot &p : roster_.pilots) {
        const bool in = std::any_of(h->lineup.cbegin(), h->lineup.cend(),
                                    [&](const heats::Slot &s) { return s.pilotId == p.id; });
        if (in) continue;
        const heats::Slot s = slotOf(p.id, freeChannel(*h));
        heats::assign(roster_, h->id, s.pilotId, s.channel, s.hdzero);
        break;
    }
    say(QString());
    showLineup();
}

void HeatsDialog::slotChanged(int row, const QString &pilotId, const QString &pin) {
    const QString heatId = currentHeat();
    const heats::Heat *h = heats::heat(roster_, heatId);
    if (!h || row >= h->lineup.size()) return;
    const heats::Slot s = slotOf(pilotId, pin);
    const heats::Pilot *who = heats::pilot(roster_, pilotId);
    QString other;  // de quien es ya ese canal
    for (const heats::Slot &o : h->lineup)
        if (o.channel == s.channel && o.pilotId != h->lineup[row].pilotId && heats::pilot(roster_, o.pilotId))
            other = heats::pilot(roster_, o.pilotId)->name;
    switch (heats::setSlot(roster_, heatId, row, s)) {
        case heats::Refusal::None: say(QString()); break;
        case heats::Refusal::PilotTaken: say(tr("%1 is already in this heat.").arg(who ? who->name : QString())); break;
        case heats::Refusal::ChannelTaken:
            say(tr("%1 is already %2's channel in this heat: two video transmitters on the same frequency "
                   "interfere.").arg(s.channel, other));
            break;
        default: break;
    }
    showLineup();  // lo que quede (lo rechazado vuelve a como estaba)
}

QString HeatsDialog::currentHeat() const {
    const QListWidgetItem *it = heats_->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}

QString HeatsDialog::freeChannel(const heats::Heat &h) const {
    for (const QString &pin : channels_) {
        const heats::Slot s = slotOf(QString(), pin);
        const bool taken = std::any_of(h.lineup.cbegin(), h.lineup.cend(),
                                       [&](const heats::Slot &o) { return o.channel == s.channel; });
        if (!taken) return pin;
    }
    return channels_.value(0);
}

// Una fila de botones; en un movil en vertical, uno por linea: dos al lado no caben con la letra de la web (medido en
// un Pixel: "Anadir piloto a la manga" + "Quitar de la manga" se salian por la derecha)
QBoxLayout *HeatsDialog::buttonRow() const {
    return new QBoxLayout(portrait_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

void HeatsDialog::say(const QString &error) { error_->setText(error); }

// RotorHazard como fuente de mangas: su direccion y como va la conexion. En la web no se puede (va por https y el
// navegador no deja pedir a un http:// de la red local): no sale
QWidget *HeatsDialog::buildRotorHazard() {
    auto *g = new QGroupBox;  // el titulo, dentro: comparte linea con el estado
    auto *v = new QVBoxLayout(g);
    auto *title = new QLabel(QStringLiteral("RotorHazard"));
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    rotorHazardDot_ = new QLabel;
    rotorHazardDot_->setObjectName(QStringLiteral("rotorHazardDot"));
    rotorHazardDot_->setFixedSize(12, 12);
    rotorHazardStatus_ = new QLabel;
    rotorHazardStatus_->setObjectName(QStringLiteral("rotorHazardStatus"));
    auto *header = new QHBoxLayout;
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(rotorHazardDot_);
    header->addWidget(rotorHazardStatus_);
    v->addLayout(header);
    rotorHazard_ = new QLineEdit;
    rotorHazard_->setObjectName(QStringLiteral("rotorHazard"));
    rotorHazard_->setClearButtonEnabled(true);  // una x dentro: borrarla es dejar de usarlo
    rotorHazard_->setPlaceholderText(tr("Timer address, for example 192.168.1.50"));
    rotorHazard_->setToolTip(tr("The address of a RotorHazard timer with the FPV-PitScope plugin. Then choose "
                                "RotorHazard as the heat: its pilots and channels are pinned and the race starts and "
                                "stops with its race."));
    rotorHazardTest_ = button("rotorHazardTest", g);
    rotorHazardTest_->setText(tr("Test connection"));
    // el enchufe del boton Conectar de la ventana principal
    rotorHazardTest_->setIcon(icons::make(icons::Kind::Plug, palette().color(QPalette::ButtonText)));
    auto *row = buttonRow();
    row->addWidget(rotorHazard_, 1);
    row->addWidget(rotorHazardTest_);
    v->addLayout(row);
    rotorHazardDetail_ = new QLabel;
    rotorHazardDetail_->setObjectName(QStringLiteral("rotorHazardDetail"));
    rotorHazardDetail_->setTextFormat(Qt::PlainText);  // puede llevar lo que se escribio
    rotorHazardDetail_->setWordWrap(true);
    v->addWidget(rotorHazardDetail_);
#ifndef Q_OS_WASM
    link_ = new rotorhazard::Link(this);
    connect(link_, &rotorhazard::Link::replied, this, &HeatsDialog::rotorHazardReplied);
    connect(link_, &rotorhazard::Link::unreachable, this,
            [this](const QString &why) { showCheck(Check::Failed, tr("No answer"), rotorhazard::noAnswerText(why)); });
#else
    g->hide();
#endif
    connect(rotorHazardTest_, &QPushButton::clicked, this, &HeatsDialog::testRotorHazard);
    // otra direccion: lo que se probo era de la de antes
    const auto untested = [this] {
        showCheck(Check::Untested, rotorHazard().isEmpty() ? tr("Not used") : tr("Not tested"));
    };
    connect(rotorHazard_, &QLineEdit::textChanged, this, untested);
    untested();
    return g;
}

void HeatsDialog::setRotorHazard(const QString &address) { rotorHazard_->setText(address); }

QString HeatsDialog::rotorHazard() const { return rotorHazard_->text().trimmed(); }

QString HeatsDialog::addressError() const {
    const QString a = rotorHazard();
    if (a.isEmpty() || !rotorhazard::baseUrl(a).isEmpty()) return {};
    return tr("%1 is not an address: write the timer's, for example 192.168.1.50.").arg(a);
}

void HeatsDialog::testRotorHazard() {
#ifndef Q_OS_WASM
    if (const QString e = addressError(); !e.isEmpty()) {
        showCheck(Check::Failed, tr("Not valid"), e);
        return;
    }
    showCheck(Check::Testing, tr("Connecting..."));
    link_->setBase(rotorhazard::baseUrl(rotorHazard()));
#endif
}

void HeatsDialog::rotorHazardReplied(const rotorhazard::Reply &r) {
    switch (r.problem) {
    case rotorhazard::Problem::None: showCheck(Check::Connected, tr("Connected")); break;
    case rotorhazard::Problem::NotState:
        showCheck(Check::Failed, tr("No plugin"), rotorhazard::problemText(r));
        break;
    case rotorhazard::Problem::OtherFormat:
        showCheck(Check::Failed, tr("Different version"), rotorhazard::problemText(r));
        break;
    }
}

void HeatsDialog::showCheck(Check c, const QString &state, const QString &help) {
#ifndef Q_OS_WASM
    if (c != Check::Testing) link_->setBase(QString());  // con una respuesta basta (o ya no interesa)
#endif
    QColor colour = kNeutralColour;
    switch (c) {
    case Check::Untested: break;
    case Check::Testing: colour = warnColour(); break;
    case Check::Connected: colour = goodColour(); break;
    case Check::Failed: colour = badColour(); break;
    }
    rotorHazardDot_->setStyleSheet(QStringLiteral("background:%1; border-radius:6px;").arg(colour.name()));
    rotorHazardStatus_->setText(state);
    rotorHazardDetail_->setText(help);
    rotorHazardDetail_->setVisible(!help.isEmpty());
    rotorHazardTest_->setEnabled(c != Check::Testing && !rotorHazard().isEmpty());
}

void HeatsDialog::tryAccept() {
    if (const QString e = addressError(); !e.isEmpty()) {
        say(e);
        return;
    }
    accept();
}

void HeatsDialog::setNotice(const QString &text) { error_->setText(text); }
