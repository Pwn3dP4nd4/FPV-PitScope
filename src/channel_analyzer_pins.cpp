// ChannelAnalyzer: los canales fijados, las mangas guardadas y RotorHazard
#include "channel_analyzer.h"
#include "analyzer_parts.h"
#include "app_settings.h"
#include "heats_dialog.h"
#include "pilot_log.h"
#include "stored_json.h"
#ifndef Q_OS_WASM
#include "rotorhazard_link.h"
#endif

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QSignalBlocker>

#include <algorithm>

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
    takeLaps(s, line);  // antes de parar: al acabar se guarda su informe
    if (cmd == rotorhazard::RaceCmd::Stop && auto_.running()) setRace(false, tr("Stopped by RotorHazard"));
}

void ChannelAnalyzer::takeLaps(const rotorhazard::State &s, const rotorhazard::Lineup &line) {
    if (!s.elapsedS) return rhRace_.reset();  // sin carrera (o ya guardada): lo apuntado se queda
    const double startS = history_->raceS() - *s.elapsedS;
    if (!rhRace_) {
        if (s.status != rotorhazard::Status::Racing || !auto_.running()) return;
        rhRace_ = RhRace{s.heatId, startS};
    }
    if (rhRace_->heatId != s.heatId) return;
    // una respuesta que se atiende tarde (la ventana, ocupada) solo puede dar una salida posterior: vale la primera
    rhRace_->startS = std::min(rhRace_->startS, startS);
    const auto &pilots = race_.health();
    for (int k = 0; k < line.lineup.size(); k++)
        for (int i = 0; i < int(pilots.size()); i++) {
            const advisor::Candidate &ch = pilots[size_t(i)].ch;
            if (ch.hdzero || ch.name != line.lineup[k].channel.toStdString()) continue;
            QVector<racerec::Lap> laps;
            for (const rotorhazard::Lap &l : s.seats[line.seats[k]].laps)
                laps.push_back({l.number, rhRace_->startS + l.atS, l.timeS});
            history_->setLaps(i, laps);
        }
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
