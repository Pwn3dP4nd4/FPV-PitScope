// ChannelAnalyzer: el seguimiento de carrera, su auto-inicio y su historial
#include "channel_analyzer.h"
#include "analyzer_parts.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "app_name.h"
#include "app_settings.h"
#include "log.h"
#include "pilot_log.h"

#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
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
}  // namespace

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
    auto *menu = new QMenu(this);  // popup() y no exec(): en la web (un hilo) pararia la app
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (const auto &m : ms) {
        if (m.from != row || m.from >= static_cast<int>(hs.size())) continue;
        const QString t = QStringLiteral("%1 \u2192 %2").arg(QString::fromStdString(hs[m.from].ch.name),
                                                             QString::fromStdString(m.to.name));
        QAction *a = menu->addAction(canApplyAlone(m) ? tr("Apply %1 only").arg(t)
                                                     : tr("Apply %1 only (apply the others first)").arg(t));
        a->setEnabled(canApplyAlone(m));
        // con el menu abierto siguen llegando barridos: solo si sigue recomendada (y cabe sola)
        connect(a, &QAction::triggered, this, [this, m] {
            const auto v = stillValid({m});
            if (!v.empty() && canApplyAlone(v.front())) applyMoves(v);
        });
    }
    if (ms.size() > 1) {
        QAction *all = menu->addAction(tr("Apply all (%1)").arg(ms.size()));
        // todas o ninguna: cada una cuenta con las anteriores ya aplicadas
        connect(all, &QAction::triggered, this, [this, ms] {
            const auto v = stillValid(ms);
            if (v.size() == ms.size()) applyMoves(v);
        });
    }
    if (menu->isEmpty()) delete menu;
    else menu->popup(raceTable_->viewport()->mapToGlobal(pos));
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

QVector<Pilot> ChannelAnalyzer::racePilots() const {
    QVector<Pilot> out;
    for (const Pilot &p : last_.pilots)
        if (p.ageS < kRaceHoldS) out << p;
    return out;
}

std::vector<advisor::Signal> ChannelAnalyzer::raceSignals() const {
    // visto hace menos de kRaceHoldS: los pilotos se miden menos a menudo que el espectro. Su SNR cuenta si se midio
    // desde el barrido anterior: el seguimiento va al acabar el barrido y el piloto se mide en su paso, segundos
    // antes. Medido con el adaptador (2026-12-03): con "en el ultimo segundo" (ageS == 0), "SNR 0 / 0 dB" toda la
    // carrera con R1 medido a 53, 47, 21 y 39 dB
    const double since = raceFedT_ < 0 ? kRaceHoldS : session_.now() - raceFedT_;
    std::vector<advisor::Signal> now;
    for (const Pilot &p : racePilots()) {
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
        recompute();  // a que canal estaria mejor cada uno: solo antes de la carrera (beforeRace)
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
    rhRace_.reset();  // otra carrera: la de RotorHazard, si va, se enlaza con su siguiente respuesta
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
    if (o == side_ && e->type() == QEvent::LayoutRequest) fitSide();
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

void ChannelAnalyzer::addWaitingRows(const QFont &bold) {
    const QVector<Pilot> air = racePilots();
    const std::vector<race::Seat> seats = race::roll_call(pinnedCandidates(), raceSignals());
    const bool known = session_.running() && last_.sweeps > 0;  // sin un barrido entero no se sabe quien falta
    for (int i = 0; i < pinned_.size(); i++) {
        const Pin &p = pinned_[i];
        auto *it = new QTreeWidgetItem(raceTable_, {pinText(p)});
        it->setIcon(0, pinIcon(p.hdzero ? kHdzColour : kAnalogColour));
        it->setText(1, QString::number(pinnedCandidates()[size_t(i)].mhz, 'f', 0));
        for (int c = 2; c < 7; c++) it->setText(c, QStringLiteral("-"));
        if (!known) continue;
        const race::Seat &s = seats[size_t(i)];
        it->setFont(7, bold);
        if (s.pilot >= 0) {
            it->setText(2, QStringLiteral("%1 dB").arg(air[s.pilot].snrDb, 0, 'f', 0));
            it->setText(7, tr("On the air"));
            it->setForeground(7, goodColour());
            continue;
        }
        QStringList maybe;
        for (int k : s.maybe) maybe << pilotShown(air[k]);
        it->setText(7, maybe.isEmpty() ? tr("Not seen yet")
                                       : tr("Not seen yet. On %1?").arg(maybe.join(QStringLiteral(", "))));
        it->setForeground(7, warnColour());
        if (!maybe.isEmpty())
            it->setToolTip(7, tr("These signals are on the air and on no pinned channel: one of them may be this pilot's "
                                 "VTX, on the wrong channel."));
    }
}

void ChannelAnalyzer::raceColumns(bool waiting) {
    for (int c = 3; c < 7; c++) raceTable_->setColumnHidden(c, waiting);  // lo que solo se mide en carrera
    QTreeWidgetItem *h = raceTable_->headerItem();
    h->setText(2, waiting ? tr("SNR") : tr("SNR (median / low)"));
    h->setToolTip(2, waiting ? tr("Signal-to-noise ratio of its pilot, as last measured.")
                             : tr("Signal-to-noise ratio of its pilot while seen: the median and the "
                                  "worst moments (10th percentile)."));
    h->setText(7, waiting ? tr("Status") : tr("Recommendation"));
    h->setToolTip(7, waiting ? tr("Whether its pilot is on the air and, if not, on which unpinned channels it may be.")
                             : tr("What to do with each channel: move it (→ new channel, tell the "
                                  "pilot and Apply), or why not. Right-click a row to apply only that "
                                  "one."));
}

void ChannelAnalyzer::updateRace() {
    if (!raceTable_) return;
    updateRaceControls();
    raceTable_->clear();
    QFont bold = raceTable_->font();
    bold.setBold(true);
    const int n = static_cast<int>(race_.health().size()), worst = race_.worst();
    const bool waiting = beforeRace();
    bool allOk = !waiting;
    if (waiting) addWaitingRows(bold);
    else
        for (int i = 0; i < n; i++) allOk = addRaceRow(i, i == worst && n > 1, bold) && allOk;
    raceColumns(waiting);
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
