// La ventana del analizador de 5,8 GHz: el barrido, lo que hay en el aire y los canales que recomienda. El resto de
// la clase: channel_analyzer_build.cpp (controles y textos), _pins (canales fijados y mangas) y _race (carrera)
#include "channel_analyzer.h"
#include "analyzer_parts.h"
#include "spectrum_view.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "app_settings.h"
#include "channel_names.h"
#include "collapsible.h"
#include "icons.h"
#include "log.h"
#include "notice_dialog.h"
#include "receiver_picker.h"
#include "spectrum.h"  // kp::fpv_channels()
#include "waterfall_view.h"
#include "wifi_scanner.h"
#ifdef Q_OS_WASM
#include "web_save.h"
#else
#include "rotorhazard_link.h"
#endif

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QSysInfo>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {
// MHz analizados a cada lado de los canales elegidos. 15 bastaba para su propio ancho (HDZero: 13.5), pero una senal
// digital que empieza justo debajo del canal mas bajo (un DJI pegado a R1, medido) salia siempre cortada por el
// borde del primer paso y no se reconocia nunca (src/kp_ext/digital_scan.cpp une un corte solo con el paso vecino):
// con 35 hay un paso mas a cada lado que la ve entera
constexpr double kMargin = 35;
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
    compareBtn_ = new QToolButton;
    compareBtn_->setObjectName(QStringLiteral("compare"));
    compareBtn_->setCheckable(true);
    compareBtn_->setStyleSheet(checkedButtonStyle());
    // la leyenda, la ultima: queda encima de la de la cascada
    exportBtn_ = new QToolButton;
    exportBtn_->setObjectName(QStringLiteral("exportSpectrum"));
    specHead->addWidget(exportBtn_);
    specHead->addWidget(compareBtn_);
    specHead->addWidget(holdBtn_);
    specHead->addWidget(legendButton(kSpectrumLegend, "legendButton"));
    // con icono, como el de la leyenda (del color del tema: tintIcons)
    for (QToolButton *b : {compareBtn_, holdBtn_, exportBtn_}) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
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
    connect(compareBtn_, &QToolButton::toggled, view_, &SpectrumView::setCompare);
    connect(compareBtn_, &QToolButton::toggled, this, &ChannelAnalyzer::updateGraphButtons);
    auto *exportMenu = new QMenu(exportBtn_);
    exportCsvAct_ = exportMenu->addAction(QString(), this, [this] { exportSpectrum(false); });
    exportCsvAct_->setObjectName(QStringLiteral("exportCsv"));
    exportPngAct_ = exportMenu->addAction(QString(), this, [this] { exportSpectrum(true); });
    exportPngAct_->setObjectName(QStringLiteral("exportPng"));
    exportMenu->addSeparator();
    // aqui y no en un boton suyo: a casi nadie le hace falta en cada analisis
    shareAct_ = exportMenu->addAction(QString(), this, &ChannelAnalyzer::askShareMeasurement);
    shareAct_->setObjectName(QStringLiteral("shareMeasurement"));
    exportBtn_->setMenu(exportMenu);
    exportBtn_->setPopupMode(QToolButton::InstantPopup);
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
    connect(link_, &SurveyLink::openChanged, this, &ChannelAnalyzer::receiverMissingChanged);  // tras updateOpen
    connect(receiver_, &ReceiverPicker::changed, link_, &SurveyLink::setPrefer);

    retranslate();
    state_->setText(connectFirst());  // hasta el primer estado del backend
    resize(1000, 640);
    recompute();
}

void ChannelAnalyzer::showAnswer(const Answer &a) {
    headline_->setText(a.headline);
    summary_->setText(a.details);
    summary_->setVisible(!a.details.isEmpty());
    answerCard_->setTone(a.tone);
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

void ChannelAnalyzer::setAdapterOpen(bool open) { link_->setRtlOpen(open); }

void ChannelAnalyzer::addEsp32c5(Backend *c5) {
    link_->addEsp32c5(c5);
    if (!session_.running() && !link_->canStart()) state_->setText(connectFirst());  // ya puede ser el
}

void ChannelAnalyzer::updateOpen() {
    receiver_->setVisible(link_->canChoose());  // el C5 se enchufa y se desenchufa
    // en marcha, su radio; parado, si hay alguna que pueda (con la preferencia del usuario)
    const bool open = session_.running() ? link_->radioOpen() : link_->canStart();
    bool lostRun;
    if (!session_.setAdapterOpen(open, &lostRun)) {
        if (!open && !session_.running()) state_->setText(connectFirst());  // puede faltar ya otra cosa
        return;
    }
    if (lostRun) {
        showStopped(QString(), link_->receiver() == receivers::Receiver::Rtl8812bu
                                       ? tr("The adapter was disconnected")
                                       : tr("The ESP32-C5 was disconnected"));
        emit runningChanged(false);
        if (link_->canStart()) return updateOpen();  // se perdio su radio, pero hay otra
    }
    startBtn_->setEnabled(open && haveChannels());
    if (!session_.running())
        state_->setText(open ? tr("Ready: choose the bands and press Start analysis.")
                             : connectFirst());
}

void ChannelAnalyzer::useAutoReceiver() { receiver_->setPrefer(receivers::Prefer::Auto); }

// lo que hay que conectar: cualquiera de las radios que puede haber
QString ChannelAnalyzer::connectFirst() const {
    if (link_->onlyPreferMissing()) return tr("The chosen receiver, RTL8812BU, is not connected.");
    if (link_->hasRtl() && link_->hasC5()) return tr("Connect the adapter or an ESP32-C5 first.");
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
    updateGraphButtons();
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

void ChannelAnalyzer::updateGraphButtons() {
    const bool any = !last_.bins.isEmpty();
    compareBtn_->setEnabled(any || compareBtn_->isChecked());  // sin nada medido, no hay referencia que guardar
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
    updateGraphButtons();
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

void ChannelAnalyzer::exportSpectrum(bool png) {
    const QString name = spectrumName() + (png ? QStringLiteral(".png") : QStringLiteral(".csv"));
#ifdef Q_OS_WASM
    webSave(spectrumFile(png), name, png ? "image/png" : "text/csv");
#else
    const QString fn = QFileDialog::getSaveFileName(this, tr("Export spectrum"), QDir::home().filePath(name),
                                                    png ? tr("PNG picture (*.png)") : tr("CSV (*.csv)"));
    if (fn.isEmpty()) return;
    QFile f(fn);
    const QByteArray bytes = spectrumFile(png);
    const bool ok = !bytes.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                    f.write(bytes) == bytes.size() && f.flush();
    if (!ok) {
        KP_LOGW("analizador: no se puede guardar el espectro en %s", qUtf8Printable(fn));
        state_->setText(tr("Could not save %1.").arg(QDir::toNativeSeparators(fn)));
        return;
    }
    KP_LOGI("analizador: espectro guardado en %s", qUtf8Printable(fn));
#endif
}

measurement::Measurement ChannelAnalyzer::currentMeasurement() const {
    measurement::Measurement m;
    m.when = surveyAt_;
    m.version = QApplication::applicationVersion();
    m.platform = measurement::platformName();
    m.os = QSysInfo::prettyProductName();
    m.receiver = link_->receiver();
    m.demo = link_->radio()->name() == QLatin1String("demo");
    m.region = region();
    m.memoryS = memory_->currentData().toInt();
    m.data = last_;
    m.mine = mineForView();
    m.pinned = pinnedCandidates();
    m.wifi = wifiMem_.known(surveyT_);
    m.picks = advice_.picks;
    return m;
}

static QString measurementName(const measurement::Measurement &m) {
    return m.when.toString(QStringLiteral("'medicion-'yyyyMMdd-HHmmss'.json'"));
}

void ChannelAnalyzer::askShareMeasurement() {
    auto *d = new QDialog(this);  // sin exec(): en la web no se puede esperar, y el analisis sigue
    d->setObjectName(QStringLiteral("shareNotice"));
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Share measurement"));
    auto *text = new QLabel(
        tr("Send this measurement to help improve the analyzer?") + QStringLiteral("\n\n") +
        tr("It is one file with the spectrum, the receiver used and what the app detected, without pilot or WiFi "
           "names. It is most useful after a few sweeps and with the channels in use pinned.\n\n"
           "Publishing opens a form on GitHub, partly filled in: drag the file there and complete it. You need a "
           "GitHub account, what you send is public, and nothing is published until you submit the form."));
    auto *save = new QPushButton(tr("Save report..."));
    save->setObjectName(QStringLiteral("saveMeasurement"));
    save->setDefault(true);
    auto *publish = new QPushButton(tr("Publish on GitHub..."));
    publish->setObjectName(QStringLiteral("publishMeasurement"));
    auto *cancel = new QPushButton(tr("Cancel"));
    cancel->setObjectName(QStringLiteral("cancelMeasurement"));
    const int side = style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, this);
    const QPixmap icon = style()->standardIcon(QStyle::SP_MessageBoxInformation, nullptr, this).pixmap(side, side);
    QBoxLayout *buttons = layOutNotice(d, this, icon, text, QSize(560, 340));
    for (QPushButton *b : {save, publish, cancel}) {
        buttons->addWidget(b);
        connect(b, &QPushButton::clicked, d, &QDialog::close);
    }
    // la medida de ahora, al pedirla: con el aviso abierto llegan mas barridos, o se limpia
    const measurement::Measurement m = currentMeasurement();
    // en cola: el dialogo de guardar espera dentro del clic, y el aviso se borra al cerrarse
    connect(save, &QPushButton::clicked, this, [this, m] { saveMeasurement(m); }, Qt::QueuedConnection);
    connect(publish, &QPushButton::clicked, this, [this, m] { publishMeasurement(m); });
    d->open();
}

#ifdef Q_OS_WASM
void ChannelAnalyzer::saveMeasurement(const measurement::Measurement &m) {
    webSave(measurement::toJson(m), measurementName(m), "application/json");
}

void ChannelAnalyzer::publishMeasurement(const measurement::Measurement &m) {
    saveMeasurement(m);
    QDesktopServices::openUrl(measurement::formUrl(m));
}
#else
// La ultima carpeta elegida al guardar; si no, junto a las grabaciones y los informes de carrera
// (Documentos/FPV-PitScope), en la suya
QString ChannelAnalyzer::measurementDir() {
    const QString def = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                        QLatin1String(kAppName) + QStringLiteral("/mediciones");
    const QString dir = appSettings().value("analyzer/shareDir", def).toString();
    QDir().mkpath(dir);
    return dir;
}

bool ChannelAnalyzer::writeMeasurement(const measurement::Measurement &m, const QString &fn) {
    const QByteArray bytes = measurement::toJson(m);
    QFile f(fn);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.flush()) {
        KP_LOGW("analizador: no se puede guardar la medicion en %s", qUtf8Printable(fn));
        // un dialogo: en marcha, el texto de estado dura lo que tarda la siguiente actualizacion (1 s)
        QMessageBox::warning(this, kAppName, tr("Could not save %1.").arg(QDir::toNativeSeparators(fn)));
        return false;
    }
    KP_LOGI("analizador: medicion guardada en %s", qUtf8Printable(fn));
    return true;
}

void ChannelAnalyzer::saveMeasurement(const measurement::Measurement &m) {
    const QString fn = QFileDialog::getSaveFileName(
        this, tr("Share measurement"), QDir(measurementDir()).filePath(measurementName(m)), tr("JSON (*.json)"));
    if (fn.isEmpty() || !writeMeasurement(m, fn)) return;
    appSettings().setValue("analyzer/shareDir", QFileInfo(fn).absolutePath());
}

void ChannelAnalyzer::publishMeasurement(const measurement::Measurement &m) {
    const QString dir = measurementDir();
    if (!writeMeasurement(m, QDir(dir).filePath(measurementName(m)))) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));  // ahi esta, para arrastrarlo al formulario
    QDesktopServices::openUrl(measurement::formUrl(m));
}
#endif

void ChannelAnalyzer::onSurvey(const SurveyData &d) {
    if (!session_.running()) return;
    // el barrido de 2,4 GHz (src/elrs_analyzer.h), de antes de empezar este: no es de aqui
    if (!d.bins.isEmpty() && d.bins.front().mhz < 3000) return;
    session_.onData();
    last_ = d;
    updateGraphButtons();
    floor_.add(d.sweeps, d.floorDb);
    waterfall_->add(d, qint64(session_.now() * 1000));
    // el mismo nombre que en la ventana principal ("mio" va con Pilot::airId, no con el nombre)
    for (Pilot &p : last_.pilots) chnames::apply(p);
    airIds_.assign(last_.pilots);
    surveyT_ = session_.now();
    surveyAt_ = QDateTime::currentDateTime();
    rememberOwn();
    for (const Pilot &p : last_.pilots)
        if (onAir(p)) seenT_[p.airId] = surveyT_ - p.ageS;
    // el backend manda el espectro varias veces por segundo, a medio barrido o no: lo que va por barrido,
    // solo con uno nuevo
    const bool newSweep = d.sweeps != lastSweep_;
    lastSweep_ = d.sweeps;
    updateAir();
    if (newSweep) feedWifi();
    double lo, hi;
    range(lo, hi);
    state_->setText(d.sweeps == 0 ? tr("Analysing %1-%2 MHz: first sweep...").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0)
                                  : tr("Analysing %1-%2 MHz: sweep %3.")
                                        .arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0).arg(d.sweeps));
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
            race_.update(bins, memory_->currentData().toInt(), air, wifiMem_.known(surveyT_),
                         surveyT_);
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

QString ChannelAnalyzer::noteText(const advisor::Pick &p, const std::vector<advisor::Wifi> &wifi,
                                  const WifiScanner *names) const {
    QStringList n;
    if (p.r.busy >= 0 && p.r.busy < seenIdx_.size()) {
        const Pilot &s = last_.pilots[seenIdx_[p.r.busy]];
        n << tr("already in use (%1)").arg(pilotShown(s));
    }
    for (auto k : p.notes) {
        switch (k) {
        case advisor::Note::TooClose: n << tr("closer than ideal to another pilot"); break;
        case advisor::Note::Partial: n << tr("partly outside the analysed range"); break;
        case advisor::Note::Busy: break;  // ya dicho arriba
        }
    }
    if (p.imd)
        n << tr("intermodulation from %1 and %2 lands here")
                 .arg(QString::fromStdString(p.imd->twice), QString::fromStdString(p.imd->minus));
    if (p.r.burst > 0.1f) n << tr("WiFi-like bursts nearby");
    if (p.r.wifi >= 0 && p.r.wifi < static_cast<int>(wifi.size())) {
        const advisor::Wifi &w = wifi[p.r.wifi];
        // encima o solo rozando su borde: la parte del canal WiFi que pisa
        const double half = advisor::width(p.r.ch) / 2;
        const double on = std::min(p.r.ch.mhz + half, w.mhz + advisor::kWifiOccupied / 2) -
                          std::max(p.r.ch.mhz - half, w.mhz - advisor::kWifiOccupied / 2);
        const QString net = withWifiNames(QString::number(w.ch), names, w.mhz, w.mhz);
        if (p.r.wifi_block)  // el ancho antes que la red: su nombre es de cualquiera y puede llevar un "%2"
            n << tr("in the block, up to %1 MHz, of WiFi network %2: hit if it uses its whole width")
                     .arg(qRound(w.block_hi - w.block_lo)).arg(net);
        else if (on < advisor::kWifiOccupied / 2) n << tr("its edge overlaps WiFi network %1").arg(net);
        else if (!w.now) n << tr("on WiFi network %1: seen in the last minutes, not right now").arg(net);
        else if (w.traffic) n << tr("on WiFi network %1: in use").arg(net);
        else n << tr("on WiFi network %1: quiet now, not when it is used").arg(net);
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
    better_ = haveData && !heatId_.isEmpty() && beforeRace() ? betterChannels(bins, seen, wifi, a)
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
    if (const QString n = noteText(p, wifi, wifiScan_); !n.isEmpty()) note << n;
    if (p.pinned)
        // se da por mio sin preguntar (los fijados se guardan: otro dia puede ser otro piloto): que se vea
        for (const Pilot &pl : last_.pilots)
            if (onAir(pl) && onPinned({p.r.ch}, pl)) {
                // R6 y B7 estan a 4 MHz: si puede ser el canal fijado, ese nombre y no el elegido otro dia
                const QString name = QString::fromStdString(p.r.ch.name);
                note << tr("%1 is on the air here: taken as yours (if it is not, unpin this channel)")
                            .arg(pl.altNames.contains(name) ? name : pilotShown(pl));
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
                       .arg(wifiChannels(a.wifi, QStringLiteral("\u2013"), wifiScan_)
                                .join(QStringLiteral(", ")).toHtmlEscaped());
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

QStringList ChannelAnalyzer::wifiChannels(const std::vector<advisor::Wifi> &wifi, const QString &dash,
                                          const WifiScanner *names) {
    QStringList chs;
    for (const auto &g : advisor::group_wifi(wifi)) chs << wifiGroupText(g, dash, names);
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
        const QString note = noteText(p, a.wifi, nullptr);  // sin nombres de red: son de otros
        // la clave, con lo que se recomienda y no con su texto: el de una red WiFi cambia casi en cada barrido
        // ("ahora callada" / "vista hace poco" / "en uso") sin que cambie nada de lo recomendado
        QString k = name + (p.pinned ? QStringLiteral("*") : QString());
        for (auto n : p.notes) k += QLatin1Char('n') + QString::number(static_cast<int>(n));
        if (p.imd) k += QStringLiteral("i");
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
    const QStringList wifiChs = wifiChannels(a.wifi, QStringLiteral("-"), nullptr);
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
