#include "race_history.h"
#include "analyzer_style.h"
#include "table_rows.h"
#include "icons.h"
#include "app_settings.h"
#include "log.h"
#include "plain_tip.h"
#include "race_report.h"
#ifdef Q_OS_WASM
#include "web_save.h"
#endif

#include <QApplication>
#include <QBuffer>
#include <QDesktopServices>
#include <QDialog>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QLocale>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

namespace {
// lo que se guarda a mano (informe, datos): "carrera-20261216-1830.html"
QString savedName(const char *ext) {
    return QStringLiteral("carrera-%1.%2")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmm")), QLatin1String(ext));
}
using racerec::raceTime;

// la miniatura de la imagen de un video flojo en las listas (4:3, como el video analogico)
const QSize kThumb(64, 48);
// la imagen de un video flojo que se guarda (para verla en grande, el informe y los datos): como mucho este ancho y
// esta calidad JPEG (addShot)
constexpr int kShotWidth = 640, kShotQuality = 60;
// lo mas que se guarda del historial en los ajustes (keepIn), en caracteres: de sobra por debajo de localStorage
constexpr int kKeepMaxBytes = 3000000;
// los informes guardados a mano que se recuerdan (ajustes) y los que se listan para abrirlos (con los autoguardados)
constexpr int kRememberedReports = 10, kListedReports = 12;

QColor catColour(int c) {  // Cat: graves, avisos, cambios, informacion
    const QColor cs[] = {badColour(), warnColour(), kInfoColour, kNeutralColour};
    return cs[std::clamp(c, 0, 3)];
}
}  // namespace

RaceHistory::RaceHistory(QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->addLayout(topRow_ = buildTop());
    histVerdict_ = new QLabel;
    histVerdict_->setObjectName(QStringLiteral("historyVerdict"));
    histVerdict_->setWordWrap(true);
    histVerdict_->setTextFormat(Qt::RichText);
    v->addWidget(histVerdict_);  // a lo ancho: entre los botones, en una ventana estrecha, se partia en 7 lineas
    histStack_ = new QStackedWidget;
    histStack_->addWidget(buildPilotView());
    histStack_->addWidget(buildTimeline());
    v->addWidget(histStack_, 1);
    histHint_ = new QLabel;
    histHint_->setWordWrap(true);
    v->addWidget(histHint_);  // encima de los botones: en su fila no cabian en una ventana estrecha
    v->addLayout(buttonRow_ = buildButtons());
    retranslate();
}

// arriba: que carrera, que vista (por piloto / cronologica) y los informes; debajo, el veredicto
void RaceHistory::setCompact(bool on) {
    for (QBoxLayout *row : {topRow_, buttonRow_})
        row->setDirection(on ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    // en una pestana oculta Qt no rehace los tamanos de los de arriba (lo haria al mostrarla): el analizador seguiria
    // pidiendo el ancho de antes, y en el movil saldria la barra horizontal. updateGeometry: el tamano guardado de
    // este en el layout de su padre; invalidate: los de cada layout hasta la ventana
    updateGeometry();
    for (QWidget *w = this; w; w = w->parentWidget())
        if (w->layout()) w->layout()->invalidate();
}

QHBoxLayout *RaceHistory::buildTop() {
    auto *top = new QHBoxLayout;
    histRace_ = new QComboBox;
    histRace_->setObjectName(QStringLiteral("historyRace"));
    histRace_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(histRace_, &QComboBox::activated, this, [this] {
        pilotPicked_ = false;
        rebuild();
    });
    top->addWidget(histRace_);
    histView_ = new QComboBox;
    histView_->setObjectName(QStringLiteral("historyView"));
    histView_->addItem(QString());  // por piloto
    histView_->addItem(QString());  // cronologico
    connect(histView_, &QComboBox::currentIndexChanged, this, [this](int i) { histStack_->setCurrentIndex(i); });
    top->addWidget(histView_);
    top->addStretch(1);
    // aqui y no con los botones de abajo: en su fila no cabian en la ventana mas estrecha
    histReport_ = new QPushButton;
    histReport_->setObjectName(QStringLiteral("historyReport"));
    auto *formats = new QMenu(this);
    reportHtml_ = formats->addAction(QString(), this, &RaceHistory::saveReport);
    reportHtml_->setObjectName(QStringLiteral("reportHtml"));
    reportPdf_ = formats->addAction(QString(), this, &RaceHistory::savePdf);
    reportPdf_->setObjectName(QStringLiteral("reportPdf"));
    connect(histReport_, &QPushButton::clicked, this,
            [this, formats] { formats->popup(histReport_->mapToGlobal(QPoint(0, histReport_->height()))); });
    top->addWidget(histReport_, 0, Qt::AlignTop);
    histReports_ = new QToolButton;  // al lado: los ya guardados, para abrirlos sin ir a buscarlos a la carpeta
    histReports_->setObjectName(QStringLiteral("historyReports"));
    histReports_->setAutoRaise(true);
    histReports_->setPopupMode(QToolButton::InstantPopup);
    histReports_->setMenu(new QMenu(this));
    connect(histReports_->menu(), &QMenu::aboutToShow, this, &RaceHistory::fillReportsMenu);
    top->addWidget(histReports_, 0, Qt::AlignTop);
    histAuto_ = new QToolButton;  // y el autoguardado: es lo mismo, pero solo al acabar cada carrera
    histAuto_->setObjectName(QStringLiteral("historyAutosave"));
    histAuto_->setAutoRaise(true);
    histAuto_->setPopupMode(QToolButton::InstantPopup);
    histAuto_->setMenu(buildAutosaveMenu());
    top->addWidget(histAuto_, 0, Qt::AlignTop);
#ifdef Q_OS_WASM
    histAuto_->hide();  // en el navegador no hay carpeta donde guardar solo: se descarga a mano (saveReport, save)
    histReports_->hide();  // ni donde buscar los guardados: estan en las descargas
#endif
    histWindow_ = new QToolButton;
    histWindow_->setObjectName(QStringLiteral("historyDetach"));
    histWindow_->setAutoRaise(true);
    connect(histWindow_, &QToolButton::clicked, this, &RaceHistory::windowToggled);
    top->addWidget(histWindow_, 0, Qt::AlignTop);
    return top;
}

// por piloto: la tabla de pilotos y, al lado, los eventos del elegido
QWidget *RaceHistory::buildPilotView() {
    auto *split = new QSplitter(Qt::Horizontal);
    pilotTable_ = new QTreeWidget;
    pilotTable_->setObjectName(QStringLiteral("historyPilots"));
    pilotTable_->setRootIsDecorated(false);
    pilotTable_->setColumnCount(7);
    pilotTable_->header()->setStretchLastSection(false);
    showRows(pilotTable_, 6);
    // rebuildPilotView bloquea las senales: lo que llega aqui lo ha elegido el usuario
    connect(pilotTable_, &QTreeWidget::currentItemChanged, this, [this] {
        pilotPicked_ = true;
        showPilotEvents();
    });
    split->addWidget(pilotTable_);
    auto *right = new QWidget;
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    pilotInfo_ = new QLabel;
    pilotInfo_->setObjectName(QStringLiteral("historyPilotInfo"));
    pilotInfo_->setWordWrap(true);
    pilotInfo_->setTextFormat(Qt::RichText);
    rv->addWidget(pilotInfo_);
    pilotEvents_ = new QTreeWidget;
    pilotEvents_->setObjectName(QStringLiteral("historyEvents"));
    pilotEvents_->setColumnCount(3);
    pilotEvents_->header()->setStretchLastSection(true);
    showRows(pilotEvents_, 6);
    pilotEvents_->setWordWrap(true);
    pilotEvents_->setIconSize(kThumb);  // la imagen de un video flojo (solo esas filas son mas altas)
    connect(pilotEvents_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        const QVariant i = it->data(0, Qt::UserRole);
        if (i.isValid()) showShot(i.toInt());
    });
    rv->addWidget(pilotEvents_, 1);
    split->addWidget(right);
    split->setStretchFactor(0, 5);
    split->setStretchFactor(1, 6);
    return split;
}

// cronologica: todos los eventos, uno por fila
QWidget *RaceHistory::buildTimeline() {
    histTable_ = new QTreeWidget;
    histTable_->setObjectName(QStringLiteral("historyTimeline"));
    histTable_->setRootIsDecorated(false);
    histTable_->setColumnCount(5);
    histTable_->header()->setStretchLastSection(true);
    showRows(histTable_, 6);
    histTable_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    histTable_->setWordWrap(true);
    histTable_->setIconSize(kThumb);
    connect(histTable_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        const QVariant i = it->data(3, Qt::UserRole);
        if (i.isValid()) showShot(i.toInt());
    });
    return histTable_;
}

// abajo: la explicacion y copiar, guardar y borrar
QHBoxLayout *RaceHistory::buildButtons() {
    auto *r = new QHBoxLayout;
    r->addStretch(1);
    histCopy_ = new QPushButton;
    histCopy_->setObjectName(QStringLiteral("historyCopy"));
    connect(histCopy_, &QPushButton::clicked, this,  // la carrera elegida arriba, como el informe
            [this] { QApplication::clipboard()->setText(historyText(false, QString(), histRace())); });
    r->addWidget(histCopy_);
    histSave_ = new QPushButton;
    connect(histSave_, &QPushButton::clicked, this, &RaceHistory::save);
    r->addWidget(histSave_);
    histClear_ = new QPushButton;
    histClear_->setObjectName(QStringLiteral("historyClear"));
    connect(histClear_, &QPushButton::clicked, this, &RaceHistory::askClear);
    r->addWidget(histClear_);
    return r;
}

void RaceHistory::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    if (e->type() == QEvent::PaletteChange && histWindow_) setInWindow(inWindow_);  // los iconos, del color del tema
    QWidget::changeEvent(e);
}

void RaceHistory::retranslate() {
    histTable_->setHeaderLabels({tr("Time"), tr("Race"), tr("Channel"), tr("Event"), tr("Details")});
    histTable_->headerItem()->setToolTip(1, tr("Time since race tracking started (sweep number in the tooltip)."));
    histHint_->setText(tr("Warnings, recommendations and changes of every race since the program started, and a "
                          "summary of each channel when it stops."));
    // sin etiqueta "Carrera:" delante (lo que dice ya lo deja claro): su sitio es del engranaje del autoguardado
    histRace_->setToolTip(tr("Which race to show, copy and report: all, or one of them."));
    histView_->setItemText(0, tr("By pilot"));
    histView_->setItemText(1, tr("Timeline"));
    histView_->setToolTip(tr("By pilot: who had the most trouble and which, grouped as serious, warnings, channel "
                             "changes and information. Timeline: every event in order."));
    pilotTable_->setHeaderLabels({tr("Pilot"), tr("Video"), tr("Serious"), tr("Warnings"), tr("Changes"), tr("Info"),
                                  QString()});
    pilotTable_->headerItem()->setToolTip(0, tr("One pilot per pinned channel when the race started, with the "
                                                "channels it went through."));
    pilotTable_->headerItem()->setToolTip(1, tr("Estimated video quality (dB, more is better) and its SNR in the "
                                                "worst moments. After a move, only on its new channel."));
    pilotTable_->headerItem()->setToolTip(2, tr("Its channel gave it trouble: someone else on top of it or "
                                                "interference (move recommended, or no better free channel)."));
    pilotTable_->headerItem()->setToolTip(3, tr("Weak video that is not the channel's fault (antennas, power, "
                                                "distance), or a signal that would not go away."));
    pilotTable_->headerItem()->setToolTip(4, tr("Channel changes applied."));
    pilotEvents_->setHeaderLabels({tr("Event"), tr("Race"), tr("Details")});
    histCopy_->setText(tr("Copy as text"));
    histCopy_->setToolTip(
        tr("The race chosen above (or all), one line per event, to paste in a message or an e-mail."));
    histSave_->setText(tr("Export..."));
    histSave_->setToolTip(tr("The events as a table (CSV) or text, to open in a spreadsheet; the pictures go in a "
                             "folder next to it."));
    histReport_->setText(tr("Report..."));
    autoTitle_->setText(tr("When each race ends, save automatically:"));
    autoReport_->setText(tr("Its report"));
    autoPdf_->setText(tr("Its report as PDF"));
    autoCsv_->setText(tr("Its data (CSV and pictures)"));
    autoDir_->setText(tr("Folder: %1 (change...)").arg(QDir::toNativeSeparators(autosaveDir())));
    autoOpen_->setText(tr("Open the folder"));
    setInWindow(inWindow_);
    histReport_->setToolTip(tr("A web page or a PDF, to read, send or print: each pilot with its weak video "
                               "pictures and times, and the timeline. Of the race chosen above."));
    reportHtml_->setText(tr("Web page (HTML)..."));
    reportPdf_->setText(tr("PDF..."));
    const QString autoTip = tr("Automatic saving: the report and/or the data of each race, when it ends.");
    histAuto_->setText(autoTip);  // lo que lee un lector de pantalla
    histAuto_->setToolTip(autoTip);
    const QString openTip = tr("Open a report already saved: automatically when each race ended, or by hand.");
    histReports_->setText(openTip);
    histReports_->setToolTip(openTip);
    histClear_->setText(tr("Clear history"));
    histClear_->setToolTip(tr("Removes the events and pictures of the races already finished, and the events so far "
                              "of the one running (it carries on)."));
    rebuild();
}

QString RaceHistory::catName(Cat c) const {
    switch (c) {
    case Cat::Serious: return tr("Serious");
    case Cat::Warning: return tr("Warnings");
    case Cat::Change: return tr("Channel changes");
    case Cat::Info: break;
    }
    return tr("Information");
}

void RaceHistory::beginRace(const std::vector<race::ChannelHealth> &pilots, const QStringList &channels,
                            const QVector<Who> &who) {
    raceClock_.start();  // sus tiempos, desde aqui
    RaceRec r;
    r.no = races_.isEmpty() ? 1 : races_.back().no + 1;
    r.start = QDateTime::currentDateTime();
    for (size_t i = 0; i < pilots.size(); i++) {
        PilotRec p;
        p.channels << channels.value(static_cast<int>(i));
        p.pilotId = who.value(static_cast<int>(i)).id;
        p.name = who.value(static_cast<int>(i)).name;
        p.health = pilots[i];
        r.pilots.push_back(p);
    }
    races_.push_back(r);
    pilotPicked_ = false;
    changed();
    rebuild();
    // la nueva, elegida (si se estaba viendo una concreta)
    if (histRace_->currentIndex() > 0) {
        histRace_->setCurrentIndex(1);
        rebuild();
    }
}

void RaceHistory::syncHealth(const std::vector<race::ChannelHealth> &hs) {
    if (races_.isEmpty()) return;
    auto &ps = races_.back().pilots;
    for (int i = 0; i < static_cast<int>(hs.size()) && i < ps.size(); i++) ps[i].health = hs[i];
    changed();
}

void RaceHistory::addSweep(int sweep, const std::vector<race::ChannelHealth> &hs) {
    if (races_.isEmpty()) return;
    auto &ps = races_.back().pilots;
    const double t = raceS();
    for (int i = 0; i < static_cast<int>(hs.size()) && i < ps.size(); i++) {
        const race::ChannelHealth &h = hs[i];
        racerec::Sample x;
        x.raceS = t;
        x.seen = h.now_seen;
        x.measured = h.now != race::Look::Unknown;
        x.snr = h.now_snr;
        // flojo con buena SNR: es que alguien mas emite encima (race::look)
        x.intruder = h.now == race::Look::Bad && h.now_snr >= race::kLowSnrDb;
        ps[i].samples << x;
        if (x.seen) addDropout(sweep, i);
    }
    changed();
}

void RaceHistory::setLaps(int pilot, const QVector<racerec::Lap> &laps) {
    if (races_.isEmpty() || pilot < 0 || pilot >= races_.back().pilots.size()) return;
    races_.back().pilots[pilot].laps = laps;
}

void RaceHistory::addDropout(int sweep, int pilot) {
    // los cortes se deciden en un solo sitio (racerec::dropouts): si el ultimo acaba en este barrido, es nuevo
    const RaceRec &r = races_.back();
    QVector<double> moves;
    for (const RaceEvent &e : events_)
        if (e.race == r.no && e.pilot == pilot && e.kind == Ev::Applied) moves << e.raceS;
    const racerec::Pilot &p = r.pilots[pilot];
    const QVector<racerec::Gap> gaps = racerec::dropouts(p, moves);
    if (gaps.isEmpty() || gaps.back().toS != p.samples.back().raceS) return;
    const racerec::Gap &g = gaps.back();
    const QDateTime from = r.start.addMSecs(qint64(g.fromS * 1000));
    RaceEvent e = makeEvent(Ev::Lost, sweep, p.channels.value(g.channel),
                            tr("Not seen for %1").arg(raceTime(g.toS - g.fromS)),
                            tr("From %1 (+%2, its last SNR measured) until it was seen again.")
                                .arg(from.toString(QStringLiteral("HH:mm:ss")), raceTime(g.fromS)),
                            pilot);
    e.fromS = g.fromS;  // desde cuando, para los datos exportados (historyText)
    pushEvent(e);
}

void RaceHistory::clear(bool keepCurrent) {
    events_.clear();
    // la carrera en marcha sigue (sus eventos nuevos van a la misma); las ya terminadas se olvidan
    if (keepCurrent && !races_.isEmpty()) races_ = {races_.back()};
    else races_.clear();
    const int keep = races_.isEmpty() ? -1 : races_.back().no;
    episodes_.erase(std::remove_if(episodes_.begin(), episodes_.end(),
                                   [&](const racerec::Episode &e) { return e.race != keep; }),
                    episodes_.end());
    changed();
    rebuild();
}

const RaceHistory::RaceRec *RaceHistory::raceRec(int no) const {
    for (const auto &r : races_)
        if (r.no == no) return &r;
    return nullptr;
}

QString RaceHistory::pilotLabel(int race, int pilot, bool withRace) const {
    const QString pre = withRace ? tr("Race %1").arg(race) + QStringLiteral(" · ") : QString();
    const RaceRec *r = raceRec(race);
    if (pilot < 0) return pre + tr("Whole race");
    if (!r || pilot >= r->pilots.size()) return pre + tr("Pilot %1").arg(pilot + 1);
    const PilotRec &p = r->pilots[pilot];
    const QString chs = p.channels.join(QStringLiteral(" → "));
    return pre + racerec::pilotName(p, pilot) + (chs.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(chs));
}

int RaceHistory::histRace() const { return histRace_->currentData().toInt(); }

bool RaceHistory::histShows(const RaceEvent &e) const {
    const int r = histRace();
    return r == 0 || e.race == r;
}

void RaceHistory::addEvent(Ev kind, int sweep, const QString &channel, const QString &what, const QString &detail,
                           int pilot, const QString &stats, const QString &to) {
    RaceEvent e = makeEvent(kind, sweep, channel, what, detail, pilot, stats);
    e.to = to;
    pushEvent(e);
}

RaceHistory::RaceEvent RaceHistory::makeEvent(Ev kind, int sweep, const QString &channel, const QString &what,
                                              const QString &detail, int pilot, const QString &stats) const {
    RaceEvent e;
    e.when = QDateTime::currentDateTime();
    e.raceS = raceS();
    e.sweep = sweep;
    e.kind = kind;
    e.channel = channel;
    e.what = what;
    e.detail = detail;
    e.stats = stats;
    e.race = races_.isEmpty() ? 0 : races_.back().no;
    e.pilot = pilot;
    return e;
}

void RaceHistory::pushEvent(const RaceEvent &e) {
    events_.push_back(e);
    changed();
    if (histShows(e)) {
        addHistRow(events_.size() - 1);
        histTable_->scrollToItem(histTable_->topLevelItem(histTable_->topLevelItemCount() - 1));
    }
    rebuildPilotView();
    countChanged();
}

void RaceHistory::addShot(int pilot, int episode, int sweep, const QString &channel, const QImage &image,
                          const QString &detail) {
    if (races_.isEmpty() || image.isNull()) return;
    RaceEvent e;
    e.when = QDateTime::currentDateTime();
    e.raceS = raceS();
    e.sweep = sweep;
    e.kind = Ev::Shot;
    e.channel = channel;
    e.what = tr("Weak video: picture");
    e.detail = detail;
    e.race = races_.back().no;
    e.pilot = pilot;
    e.episode = episode;
    QBuffer buf(&e.jpeg);
    buf.open(QIODevice::WriteOnly);
    // medido con las 41 imagenes de los informes del 5-12 (720 x 484, calidad 85): 126 KB de media; a 640 px y
    // calidad 60, 59 KB, y el ruido del video (lo que hay que ver) se ve igual
    const QImage small = image.width() > kShotWidth
                             ? image.scaledToWidth(kShotWidth, Qt::SmoothTransformation)
                             : image;
    small.save(&buf, "JPG", kShotQuality);
    e.thumb = image.scaled(kThumb, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // una peor del mismo empeoramiento sustituye a la de antes, y va al final: con su hora, en su sitio de la
    // cronologia (en el de la anterior quedaba delante de eventos de antes de ella)
    const auto same = [&](const RaceEvent &o) {
        return o.kind == Ev::Shot && o.race == e.race && o.pilot == pilot && o.episode == episode;
    };
    if (std::any_of(events_.begin(), events_.end(), same)) {
        events_.erase(std::remove_if(events_.begin(), events_.end(), same), events_.end());
        events_.push_back(e);
        changed();
        rebuild();
        return;
    }
    pushEvent(e);
}

void RaceHistory::episodeStarted(int pilot, int episode) {
    if (races_.isEmpty()) return;
    racerec::Episode e;
    e.race = races_.back().no;
    e.pilot = pilot;
    e.episode = episode;
    e.start = QDateTime::currentDateTime();
    e.startS = raceS();
    episodes_.push_back(e);
    changed();
}

void RaceHistory::episodeEnded(int pilot, int episode) {
    if (races_.isEmpty()) return;
    for (racerec::Episode &e : episodes_)
        if (e.race == races_.back().no && e.pilot == pilot && e.episode == episode && !e.end.isValid()) {
            e.end = QDateTime::currentDateTime();
            e.endS = raceS();
        }
    changed();
}

void RaceHistory::keepIn(const QString &key) {
    keptIn_ = key;
    if (!keepTimer_) {
        keepTimer_ = new QTimer(this);
        keepTimer_->setSingleShot(true);
        // como mucho una vez por segundo, todo de una vez (changed)
        keepTimer_->setInterval(1000);
        connect(keepTimer_, &QTimer::timeout, this, &RaceHistory::keepNow);
    }
    const QString kept = appSettings().value(key).toString();
    if (kept.isEmpty()) return;
    const std::optional<racerec::Session> s = racerec::unpack(QByteArray::fromBase64(kept.toLatin1()));
    if (!s) {
        KP_LOGW("carrera: el historial guardado no se puede leer; se empieza vacio");
        return;
    }
    events_ = s->events;
    races_ = s->races;
    episodes_ = s->episodes;
    // la que iba en marcha ya no sigue (se ha recargado la pagina): acabada en lo ultimo que se apunto de ella
    for (RaceRec &r : races_) {
        if (r.end.isValid()) continue;
        r.end = r.start;
        for (const PilotRec &p : r.pilots)
            if (!p.samples.isEmpty()) r.end = std::max(r.end, r.start.addMSecs(qint64(p.samples.back().raceS * 1000)));
        for (const RaceEvent &e : events_)
            if (e.race == r.no) r.end = std::max(r.end, e.when);
    }
    rebuild();
}

void RaceHistory::changed() {
    // desde el primer cambio, no desde el ultimo: en carrera los cambios no paran y no se guardaria nunca
    if (keepTimer_ && !keepTimer_->isActive()) keepTimer_->start();
}

void RaceHistory::keepNow() {
    const QByteArray packed = racerec::pack({events_, races_, episodes_}).toBase64();
    // localStorage admite unos 5 millones de caracteres por web: mas, y el navegador lo rechaza. Una carrera de 8
    // pilotos y 342 barridos son unos 64 KB sin comprimir (racerec::Pilot: 24 B por barrido); sin imagenes en la web
    // (las saca el RTL8812BU), hacen falta muchas carreras para llegar
    if (packed.size() > kKeepMaxBytes) {
        KP_LOGW("carrera: historial de %d KB, demasiado para guardarlo", int(packed.size() / 1024));
        return;
    }
    appSettings().setValue(keptIn_, QString::fromLatin1(packed));
    appSettings().sync();
}

void RaceHistory::setInWindow(bool on) {
    inWindow_ = on;
    const QString what = on ? tr("Back to the tab") : tr("Open in window");
    const QColor ink = palette().color(QPalette::ButtonText);
    histWindow_->setIcon(icons::make(on ? icons::Kind::PopIn : icons::Kind::PopOut, ink));
    if (histAuto_) histAuto_->setIcon(icons::make(icons::Kind::Gear, ink));
    if (histReports_) histReports_->setIcon(icons::make(icons::Kind::Folder, ink));
    histWindow_->setText(what);  // lo que lee un lector de pantalla
    histWindow_->setToolTip(on ? what : what + QStringLiteral(": ") +
                                            tr("The history in a window of its own: more room for the pictures."));
}


bool RaceHistory::writeReport(const QString &fn, int race, const QString &exported) {
    // con los datos al lado, sus imagenes ya estan en su carpeta: se enlazan (relativas al informe), no van dentro
    racereport::ImageSrc src;
    if (!exported.isEmpty())
        src = [this, rel = QFileInfo(imagesDir(exported)).fileName()](const RaceEvent &e) {
            return rel + QLatin1Char('/') + shotFile(e);
        };
    return writeReportFile(fn, racereport::html(races_, events_, episodes_, race, src).toUtf8());
}

bool RaceHistory::writePdf(const QString &fn, int race) {
    return writeReportFile(fn, racereport::pdf(races_, events_, episodes_, race));
}

bool RaceHistory::writeReportFile(const QString &fn, const QByteArray &bytes) {
    QFile f(fn);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(bytes) != bytes.size() || !f.flush()) {
        KP_LOGW("carrera: no se puede guardar el informe en %s", qUtf8Printable(fn));
        histHint_->setText(tr("Could not save %1.").arg(QDir::toNativeSeparators(fn)));
        return false;
    }
    KP_LOGI("carrera: informe guardado en %s", qUtf8Printable(fn));
    return true;
}

void RaceHistory::saveReport() {
#ifdef Q_OS_WASM
    // en el navegador, con las imagenes dentro (no hay carpeta al lado): en Android se comparte, si no se descarga
    webSave(racereport::html(races_, events_, episodes_, histRace()).toUtf8(), savedName("html"), "text/html");
    return;
#endif
    const QString existing = existingReport();
    if (existing.isEmpty()) {
        saveNewReport();
        return;
    }
    // la carrera ya tiene el suyo (guardado solo al acabar): lo normal es querer verlo, no guardar otro igual
    auto *ask = new QMessageBox(QMessageBox::Question, tr("Race report"),
                                tr("Race %1 already has a report.").arg(reportRace()),
                                QMessageBox::Open | QMessageBox::Save | QMessageBox::Cancel, this);
    ask->setInformativeText(tr("It was saved automatically when the race ended: %1")
                                .arg(QDir::toNativeSeparators(existing)));
    ask->button(QMessageBox::Open)->setText(tr("Open it"));
    ask->button(QMessageBox::Save)->setText(tr("Generate a new one..."));
    ask->setDefaultButton(QMessageBox::Open);
    ask->setAttribute(Qt::WA_DeleteOnClose);
    connect(ask, &QMessageBox::finished, this, [this, ask, existing] {
        const QAbstractButton *b = ask->clickedButton();
        if (b == ask->button(QMessageBox::Open)) openReport(existing);
        else if (b == ask->button(QMessageBox::Save)) saveNewReport();
    });
    ask->open();
}

void RaceHistory::saveNewReport() {
    const QString def = QDir::home().filePath(savedName("html"));
    const QString fn = QFileDialog::getSaveFileName(this, tr("Save race report"), def, tr("Web page (*.html)"));
    if (!fn.isEmpty() && writeReport(fn, histRace())) reportSaved(fn);
}

void RaceHistory::savePdf() {
#ifdef Q_OS_WASM
    webSave(racereport::pdf(races_, events_, episodes_, histRace()), savedName("pdf"), "application/pdf");
    return;
#endif
    const QString def = QDir::home().filePath(savedName("pdf"));
    const QString fn = QFileDialog::getSaveFileName(this, tr("Save race report"), def, tr("PDF (*.pdf)"));
    if (!fn.isEmpty() && writePdf(fn, histRace())) reportSaved(fn);
}

void RaceHistory::reportSaved(const QString &fn) {
    histHint_->setText(tr("Report saved to %1.").arg(QDir::toNativeSeparators(fn)));
    rememberReport(fn);
    openReport(fn);
}

int RaceHistory::reportRace() const {
    if (histRace() > 0) return histRace();
    return races_.size() == 1 ? races_[0].no : 0;  // todas, si solo hay una, es esa
}

QString RaceHistory::existingReport() const {
    const RaceRec *r = raceRec(reportRace());
    if (!r || !r->end.isValid()) return QString();  // la que va en marcha aun no se ha guardado
    const QString fn = QDir(autosaveDir()).filePath(racereport::autosaveName(*r) + QStringLiteral(".html"));
    return QFileInfo::exists(fn) ? fn : QString();
}

void RaceHistory::openReport(const QString &fn) { QDesktopServices::openUrl(QUrl::fromLocalFile(fn)); }

void RaceHistory::rememberReport(const QString &fn) {
    QStringList l = appSettings().value("history/savedReports").toStringList();
    l.removeAll(fn);
    l.prepend(fn);
    appSettings().setValue("history/savedReports", l.mid(0, kRememberedReports));
}

void RaceHistory::fillReportsMenu() {
    QMenu *m = histReports_->menu();
    m->clear();
    const QStringList saved = racereport::savedReports(
        autosaveDir(), appSettings().value("history/savedReports").toStringList(), kListedReports);
    for (const QString &fn : saved) {
        const QFileInfo f(fn);
        QAction *a = m->addAction(QStringLiteral("%1   %2").arg(
            QLocale().toString(f.lastModified(), QLocale::ShortFormat), f.fileName()));
        a->setObjectName(QStringLiteral("savedReport"));
        a->setToolTip(QDir::toNativeSeparators(fn));
        connect(a, &QAction::triggered, this, [this, fn] { openReport(fn); });
    }
    if (saved.isEmpty()) m->addAction(tr("No reports saved yet"))->setEnabled(false);
    m->setToolTipsVisible(true);  // donde esta cada uno
    m->addSeparator();
    QAction *other = m->addAction(tr("Other report..."), this, [this] {
        const QString fn = QFileDialog::getOpenFileName(this, tr("Open race report"), autosaveDir(),
                                                        tr("Race reports (*.html *.pdf)"));
        if (!fn.isEmpty()) openReport(fn);
    });
    other->setObjectName(QStringLiteral("otherReport"));
}

QMenu *RaceHistory::buildAutosaveMenu() {
    auto *m = new QMenu(this);
    autoTitle_ = m->addAction(QString());
    autoTitle_->setEnabled(false);  // solo el titulo
    const auto option = [&](const char *name, const char *key, bool def) {
        QAction *a = m->addAction(QString());
        a->setObjectName(QLatin1String(name));
        a->setCheckable(true);
        a->setChecked(appSettings().value(QLatin1String(key), def).toBool());
        connect(a, &QAction::toggled, this, [key](bool on) { appSettings().setValue(QLatin1String(key), on); });
        return a;
    };
    // por defecto, el informe: es lo que se lee despues; los datos, para quien los quiera en una hoja de calculo
    autoReport_ = option("autosaveReport", "history/autosaveReport", true);
    autoPdf_ = option("autosavePdf", "history/autosavePdf", false);
    autoCsv_ = option("autosaveCsv", "history/autosaveCsv", false);
    m->addSeparator();
    autoDir_ = m->addAction(QString(), this, &RaceHistory::chooseAutosaveDir);
    autoOpen_ = m->addAction(QString(), this, [] {
        QDir().mkpath(autosaveDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(autosaveDir()));
    });
    return m;
}

QString RaceHistory::autosaveDir() {
    // junto a las grabaciones (Documentos/FPV-PitScope), en su carpeta
    const QString def = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') +
                        QLatin1String(kAppName) + QStringLiteral("/carreras");
    return appSettings().value("history/autosaveDir", def).toString();
}

void RaceHistory::chooseAutosaveDir() {
    QDir().mkpath(autosaveDir());
    const QString d = QFileDialog::getExistingDirectory(this, tr("Folder for the race reports"), autosaveDir());
    if (d.isEmpty()) return;
    appSettings().setValue("history/autosaveDir", d);
    retranslate();  // la carpeta, en el desplegable
}

void RaceHistory::raceEnded() {
    if (races_.isEmpty()) return;
    races_.back().end = QDateTime::currentDateTime();
    changed();
    rebuild();  // en el desplegable de arriba, de cuando a cuando
    if (!autoReport_->isChecked() && !autoPdf_->isChecked() && !autoCsv_->isChecked()) return;
    const RaceRec &r = races_.back();
    if (!r.anySeen()) return;  // sin nadie en el aire no hay nada que guardar
    const QString dir = autosaveDir();
    if (!QDir().mkpath(dir)) {
        KP_LOGW("carrera: no se puede crear la carpeta %s", qUtf8Printable(dir));
        histHint_->setText(tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const QString base = QDir(dir).filePath(racereport::autosaveName(r));
    QStringList saved;
    const QString name = QFileInfo(base).fileName();
    bool ok = true;  // si algo falla, se queda el aviso de que fallo (writeReport / writeExport)
    // primero los datos: si se guardan, el informe enlaza sus imagenes en lugar de llevarlas dentro otra vez
    QString exported;
    if (autoCsv_->isChecked()) {
        if (writeExport(base + QStringLiteral(".csv"), r.no)) exported = base + QStringLiteral(".csv");
        else ok = false;
    }
    if (autoReport_->isChecked()) {
        if (writeReport(base + QStringLiteral(".html"), r.no, exported)) saved << name + ".html";
        else ok = false;
    }
    if (autoPdf_->isChecked()) {
        if (writePdf(base + QStringLiteral(".pdf"), r.no)) saved << name + ".pdf";
        else ok = false;
    }
    if (!exported.isEmpty()) saved << name + ".csv";
    if (ok)
        histHint_->setText(tr("Race %1 saved automatically in %2: %3.")
                               .arg(r.no)
                               .arg(QDir::toNativeSeparators(dir), saved.join(QStringLiteral(", "))));
}

void RaceHistory::setShotCell(QTreeWidgetItem *it, int col, const RaceEvent &e, int index) {
    if (e.kind != Ev::Shot) return;
    it->setIcon(col, QIcon(QPixmap::fromImage(e.thumb)));
    it->setData(col, Qt::UserRole, index);
    it->setToolTip(col, tr("Double-click to see the picture. It is what the adapter received in the pits, not what "
                           "the pilot saw in the goggles."));
}

void RaceHistory::showShot(int index) {
    if (index < 0 || index >= events_.size()) return;
    const RaceEvent &e = events_[index];
    QImage img;
    if (!img.loadFromData(e.jpeg, "JPG")) return;
    auto *d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(QStringLiteral("%1 · +%2 · %3").arg(pilotLabel(e.race, e.pilot, true), raceTime(e.raceS),
                                                         e.detail));
    auto *v = new QVBoxLayout(d);
    auto *pic = new QLabel;
    pic->setPixmap(QPixmap::fromImage(img));
    v->addWidget(pic);
    auto *note = new QLabel(tr("What the adapter received in the pits, not what the pilot saw in the goggles."));
    note->setWordWrap(true);
    v->addWidget(note);
    d->show();
}

QString RaceHistory::shotFile(const RaceEvent &e) const {
    // "carrera1-piloto2-R3-1.jpg": la carrera, el piloto, su canal y el empeoramiento (desde 1)
    return QStringLiteral("carrera%1-piloto%2-%3-%4.jpg")
        .arg(e.race).arg(e.pilot + 1).arg(e.channel).arg(e.episode + 1);
}

void RaceHistory::countChanged() {
    histCopy_->setEnabled(!events_.isEmpty());
    histSave_->setEnabled(!events_.isEmpty());
    histReport_->setEnabled(!events_.isEmpty());
    histClear_->setEnabled(!events_.isEmpty());
    emit eventsChanged(events_.size());
}

void RaceHistory::addHistRow(int index) {
    const RaceEvent &e = events_[index];
    const Ev kind = e.kind;
    auto *it = new QTreeWidgetItem(histTable_);
    it->setText(0, e.when.toString(QStringLiteral("HH:mm:ss")));
    it->setText(1, QStringLiteral("+") + raceTime(e.raceS));
    it->setToolTip(1, tr("Sweep %1").arg(e.sweep));
    it->setText(2, e.channel);
    it->setText(3, e.what);
    it->setText(4, racerec::detailWithStats(e));
    it->setToolTip(4, plainTip(racerec::detailWithStats(e)));
    it->setToolTip(2, plainTip(pilotLabel(e.race, e.pilot, true)));
    const QColor red = badColour(), orange = warnColour(), green = goodColour(), blue = kInfoColour;
    QColor col;
    switch (kind) {
    case Ev::Ok: col = green; break;
    case Ev::Warn:
    case Ev::Shot:
    case Ev::Lost: col = orange; break;
    case Ev::Problem:
    case Ev::Move: col = red; break;
    case Ev::Applied: col = blue; break;
    case Ev::Info:
    case Ev::Start:
    case Ev::Summary: break;
    }
    if (col.isValid()) it->setForeground(3, col);
    setShotCell(it, 3, e, index);
    if (kind == Ev::Info || kind == Ev::Start || kind == Ev::Move) {
        QFont bold = histTable_->font();
        bold.setBold(true);
        it->setFont(3, bold);
    }
    // donde empieza cada carrera (tambien la que sigue a cambiar los fijados a mano)
    if (kind == Ev::Start)
        for (int c = 0; c < histTable_->columnCount(); c++) it->setBackground(c, withAlpha(kNeutralColour, 40));
    for (int c = 0; c < 4; c++) histTable_->resizeColumnToContents(c);
}

void RaceHistory::rebuild() {
    // carreras para elegir: todas y cada una (la ultima primero), que se distingan solas: numero, de cuando a
    // cuando (o en marcha) y cuantos pilotos. Sin carreras no hay nada que elegir
    const int want = histRace();
    {
        const QSignalBlocker b(histRace_);
        histRace_->clear();
        histRace_->addItem(tr("All races"), 0);
        const QString hhmm = QStringLiteral("HH:mm");
        for (int i = races_.size() - 1; i >= 0; i--) {
            const RaceRec &r = races_[i];
            const int n = int(r.pilots.size());
            const QString from = r.start.toString(hhmm);
            histRace_->addItem(r.end.isValid() ? tr("Race %1 · %2–%3 · %n pilot(s)", nullptr, n)
                                                     .arg(r.no).arg(from, r.end.toString(hhmm))
                                               : tr("Race %1 · %2, in progress · %n pilot(s)", nullptr, n)
                                                     .arg(r.no).arg(from),
                               r.no);
        }
        const int at = histRace_->findData(want);
        histRace_->setCurrentIndex(at >= 0 ? at : 0);
        histRace_->setEnabled(!races_.isEmpty());
    }
    histTable_->clear();
    for (int i = 0; i < events_.size(); i++)
        if (histShows(events_[i])) addHistRow(i);
    rebuildPilotView();
    countChanged();
}

QVector<RaceHistory::PilotRow> RaceHistory::pilotRows() const { return racerec::rows(races_, events_, histRace()); }

QTreeWidgetItem *RaceHistory::addPilotRow(const PilotRow &r, bool withRace, const QFont &bold) {
    auto *it = new QTreeWidgetItem(pilotTable_);
    it->setData(0, Qt::UserRole, r.race);
    it->setData(0, Qt::UserRole + 1, r.pilot);
    it->setText(0, pilotLabel(r.race, r.pilot, withRace));
    if (r.rec && !r.rec->channels.isEmpty() && r.rec->health.ch.mhz > 0)
        it->setIcon(0, pinIcon(r.rec->health.ch.hdzero ? kHdzColour : kAnalogColour));
    if (r.rec) {
        const race::ChannelHealth &h = r.rec->health;
        if (h.seen > 0) {
            it->setText(1, QStringLiteral("%1 dB (SNR %2)").arg(h.quality, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0));
            if (h.snr_low < kLowSnrDb) it->setForeground(1, catColour(1));
        } else {
            it->setText(1, h.sweeps > 0 ? tr("not seen") : tr("no data"));
        }
        it->setToolTip(1, healthText(h, true));
    }
    for (int c = 0; c < 4; c++) {
        it->setText(2 + c, QString::number(r.n[c]));
        it->setTextAlignment(2 + c, Qt::AlignCenter);
        if (r.n[c] > 0 && c < 3) {
            it->setForeground(2 + c, catColour(c));
            it->setFont(2 + c, bold);
        }
    }
    return it;
}

QString RaceHistory::verdictText(const QVector<PilotRow> &rows, bool withRace) const {
    const PilotRow *worst = nullptr;  // el primero: rows va de mas a menos problemas
    int pilots = 0, noData = 0;
    QStringList clean;  // los que no han tenido ninguno
    for (const PilotRow &r : rows) {
        if (r.pilot < 0) continue;
        pilots++;
        if (!worst) worst = &r;
        if (r.noData()) noData++;
        else if (r.score() == 0) clean << pilotLabel(r.race, r.pilot, withRace).toHtmlEscaped();
    }
    // sin ningun barrido no se sabe como les ha ido (medido: parada al empezar, decia que a nadie le habia ido mal)
    if (pilots > 0 && noData == pilots) return tr("No data yet: no sweep in this race.");
    if (!worst || worst->score() == 0) return clean.isEmpty() ? QString() : tr("No pilot had any trouble.");
    const QString who = pilotLabel(worst->race, worst->pilot, withRace).toHtmlEscaped();
    QString v = worst->neverSeen() ? tr("Most trouble: <b>%1</b>: its pilot was never seen.").arg(who)
                                   : tr("Most trouble: <b>%1</b>: %2 serious, %3 warning(s).")
                                         .arg(who).arg(worst->n[0]).arg(worst->n[1]);
    if (!clean.isEmpty()) v += QLatin1Char(' ') + tr("No trouble: %1.").arg(clean.join(QStringLiteral(", ")));
    return v;
}

void RaceHistory::rebuildPilotView() {
    const QVector<PilotRow> rows = pilotRows();
    // lo elegido a mano se conserva al rehacer; si no, el que mas problemas ha tenido (el primero)
    int keepRace = -1, keepPilot = -2;
    if (auto *cur = pilotTable_->currentItem(); cur && pilotPicked_) {
        keepRace = cur->data(0, Qt::UserRole).toInt();
        keepPilot = cur->data(0, Qt::UserRole + 1).toInt();
    }
    const QSignalBlocker b(pilotTable_);
    const int tableScroll = pilotTable_->verticalScrollBar()->value();  // rehecha en cada barrido: no salta arriba
    pilotTable_->clear();
    QFont bold = pilotTable_->font();
    bold.setBold(true);
    QTreeWidgetItem *keep = nullptr;
    const bool withRace = histRace() == 0 && races_.size() > 1;
    for (const PilotRow &r : rows) {
        QTreeWidgetItem *it = addPilotRow(r, withRace, bold);
        if (r.race == keepRace && r.pilot == keepPilot) keep = it;
    }
    // el que mas problemas ha tenido, resaltado (si alguno ha tenido)
    const auto worst = std::find_if(rows.begin(), rows.end(), [](const PilotRow &r) { return r.pilot >= 0; });
    if (worst != rows.end() && worst->score() > 0) {
        QTreeWidgetItem *w = pilotTable_->topLevelItem(0);
        for (int c = 0; c < pilotTable_->columnCount(); c++) w->setBackground(c, withAlpha(badColour(), 50));
        w->setFont(0, bold);
        w->setToolTip(0, tr("The most trouble"));
    }
    histVerdict_->setText(verdictText(rows, withRace));
    for (int c = 0; c < pilotTable_->columnCount(); c++) pilotTable_->resizeColumnToContents(c);
    if (!keep) keep = pilotTable_->topLevelItem(0);
    if (keep) pilotTable_->setCurrentItem(keep);
    pilotTable_->verticalScrollBar()->setValue(tableScroll);
    showPilotEvents();
}

void RaceHistory::showPilotEvents() {
    // el mismo piloto que ya se mostraba (rehecho en cada barrido o evento): sus grupos abiertos o cerrados a mano y
    // el desplazamiento se conservan
    QTreeWidgetItem *now = pilotTable_->currentItem();
    const int nowRace = now ? now->data(0, Qt::UserRole).toInt() : -1;
    const int nowPilot = now ? now->data(0, Qt::UserRole + 1).toInt() : -2;
    const bool same = now && nowRace == shownRace_ && nowPilot == shownPilot_ &&
                      pilotEvents_->topLevelItemCount() == kGroups;
    const GroupsShown was = same ? groupsShown() : GroupsShown{};
    const int eventsScroll = pilotEvents_->verticalScrollBar()->value();
    shownRace_ = nowRace;
    shownPilot_ = nowPilot;
    pilotEvents_->clear();
    pilotInfo_->clear();
    if (!now) return;
    showPilotInfo(nowRace, nowPilot);
    const std::array<int, kGroups> count = addPilotEvents(nowRace, nowPilot);
    setGroupStates(count, same ? &was : nullptr);
    sizeEventColumns();
    if (same) pilotEvents_->verticalScrollBar()->setValue(eventsScroll);
}

RaceHistory::GroupsShown RaceHistory::groupsShown() const {
    GroupsShown g;
    for (int c = 0; c < kGroups; c++) {
        g.open[c] = pilotEvents_->topLevelItem(c)->isExpanded();
        g.empty[c] = pilotEvents_->topLevelItem(c)->childCount() == 0;
    }
    return g;
}

void RaceHistory::showPilotInfo(int race, int pilot) {
    const RaceRec *rr = raceRec(race);
    QString info = QStringLiteral("<b>%1</b>").arg(pilotLabel(race, pilot, true).toHtmlEscaped());
    if (rr && pilot >= 0 && pilot < rr->pilots.size())
        info += QStringLiteral(": ") + healthText(rr->pilots[pilot].health, true).toHtmlEscaped();
    pilotInfo_->setText(info);
}

// un grupo por categoria (aun sin texto) y en cada uno los eventos del piloto; devuelve cuantos hay en cada grupo
std::array<int, RaceHistory::kGroups> RaceHistory::addPilotEvents(int race, int pilot) {
    QFont bold = pilotEvents_->font();
    bold.setBold(true);
    QTreeWidgetItem *cats[kGroups] = {};
    for (int c = 0; c < kGroups; c++) {
        cats[c] = new QTreeWidgetItem(pilotEvents_);
        cats[c]->setFont(0, bold);
        cats[c]->setForeground(0, catColour(c));
        cats[c]->setFirstColumnSpanned(true);
    }
    std::array<int, kGroups> count{};
    for (int i = 0; i < events_.size(); i++) {
        const RaceEvent &e = events_[i];
        if (e.race != race || e.pilot != pilot) continue;
        const int c = static_cast<int>(category(e.kind));
        count[c]++;
        auto *it = new QTreeWidgetItem(cats[c]);
        it->setText(0, e.what);
        it->setText(1, QStringLiteral("+") + raceTime(e.raceS));
        it->setToolTip(1, e.when.toString(QStringLiteral("HH:mm:ss")) + QStringLiteral(" · ") +
                              tr("Sweep %1").arg(e.sweep));
        it->setText(2, racerec::detailWithStats(e));
        it->setToolTip(2, plainTip(racerec::detailWithStats(e)));
        if (e.kind == Ev::Ok) it->setForeground(0, goodColour());
        setShotCell(it, 0, e, i);
    }
    return count;
}

// el texto de cada grupo con su cuenta, los vacios atenuados, y cuales abiertos: los problemas abiertos y la
// informacion (OK, resumenes) cerrada, salvo que el usuario los haya dejado de otra forma (was: el mismo piloto)
void RaceHistory::setGroupStates(const std::array<int, kGroups> &count, const GroupsShown *was) {
    for (int c = 0; c < kGroups; c++) {
        QTreeWidgetItem *cat = pilotEvents_->topLevelItem(c);
        cat->setText(0, QStringLiteral("%1 (%2)").arg(catName(Cat(c))).arg(count[c]));
        if (count[c] == 0) {
            QColor dim = pilotEvents_->palette().color(QPalette::Text);  // Disabled no siempre se distingue (oscuro)
            dim.setAlpha(110);
            cat->setForeground(0, dim);
            cat->setFont(0, pilotEvents_->font());
            cat->setFlags(cat->flags() & ~Qt::ItemIsSelectable);
        }
        // un grupo que estaba vacio y ahora tiene algo, como si fuera nuevo
        const bool byDefault = count[c] > 0 && c != static_cast<int>(Cat::Info);
        cat->setExpanded(was && !was->empty[c] ? was->open[c] : byDefault);
    }
}

// con los grupos cerrados no se mide lo de dentro: un minimo para que no salga estrecha
void RaceHistory::sizeEventColumns() {
    const QFontMetrics fm(pilotEvents_->font());
    pilotEvents_->resizeColumnToContents(0);
    pilotEvents_->setColumnWidth(0, std::max(pilotEvents_->columnWidth(0), fm.horizontalAdvance(QLatin1Char('M')) * 18));
    pilotEvents_->resizeColumnToContents(1);
    pilotEvents_->setColumnWidth(1, std::max(pilotEvents_->columnWidth(1),
                                             fm.horizontalAdvance(QStringLiteral("+00:00  "))));
}

QString RaceHistory::healthText(const race::ChannelHealth &h, bool summary) {
    // sin ningun barrido no se sabe nada (medido: parada al empezar, decia que no se habia visto a nadie)
    if (h.sweeps == 0) return tr("No data yet: no sweep.");
    if (h.seen == 0) return summary ? tr("Its pilot was never seen.") : tr("Its pilot has not been seen.");
    const int intr = h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0;
    // con los decimales del idioma (QString::arg con 'f' siempre pone punto: en espanol salia "1.1 dB" aqui y
    // "1,1 dB" en el informe)
    const QString cost = QLocale().toString(h.channel_cost, 'f', 1);
    // barridos sin verlo, de cuantos (no "cortes": un corte, Ev::Lost, dura varios)
    const QString lost = tr("%1 of %2 sweeps without it (%3 %)")
                             .arg(h.lost)
                             .arg(racerec::lostOf(h))
                             .arg(racerec::lostPercent(h));
    if (summary)
        return tr("SNR %1 / %2 dB, quality %3 dB, %4, intruders %5 %, interference %6 dB (%7 sweeps).")
            .arg(h.snr_med, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0).arg(h.quality, 0, 'f', 0).arg(lost).arg(intr)
            .arg(cost).arg(h.sweeps);
    return tr("SNR %1 / %2 dB, quality %3 dB, %4, intruders %5 %, interference %6 dB.")
        .arg(h.snr_med, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0).arg(h.quality, 0, 'f', 0).arg(lost).arg(intr)
        .arg(cost);
}

void RaceHistory::askClear() {
    auto *ask = new QMessageBox(QMessageBox::Question, tr("Clear history"), tr("Clear the race history?"),
                                QMessageBox::Yes | QMessageBox::No, this);
    ask->setInformativeText(tr("The events and pictures of the finished races go, and the events so far of the one "
                               "running. It cannot be undone: export it or generate the report first to keep it."));
    ask->setDefaultButton(QMessageBox::No);
    ask->setAttribute(Qt::WA_DeleteOnClose);
    connect(ask, &QMessageBox::finished, this, [this](int r) {
        if (r == QMessageBox::Yes) emit clearRequested();
    });
    ask->open();
}

const racerec::Episode *RaceHistory::episodeOf(const RaceEvent &e) const {
    if (e.kind != Ev::Shot) return nullptr;
    for (const racerec::Episode &ep : episodes_)
        if (ep.race == e.race && ep.pilot == e.pilot && ep.episode == e.episode) return &ep;
    return nullptr;
}

QDateTime RaceHistory::startedAt(const RaceEvent &e) const {
    const RaceRec *r = raceRec(e.race);
    if (r && e.kind == Ev::Lost && e.fromS >= 0) return r->start.addMSecs(qint64(e.fromS * 1000));
    const racerec::Episode *ep = episodeOf(e);
    return ep ? ep->start : e.when;
}

std::optional<std::pair<double, double>> RaceHistory::eventSpan(const RaceEvent &e) const {
    const RaceRec *r = raceRec(e.race);
    if (!r) return std::nullopt;
    if (e.kind == Ev::Lost && e.fromS >= 0) return std::make_pair(e.fromS, e.raceS);
    const racerec::Episode *ep = episodeOf(e);
    if (!ep) return std::nullopt;
    if (ep->end.isValid()) return std::make_pair(ep->startS, ep->endS);
    // no se recupero: hasta el final de la carrera (como el informe), si ya ha acabado
    if (r->end.isValid()) return std::make_pair(ep->startS, r->start.msecsTo(r->end) / 1000.0);
    return std::nullopt;
}

QString RaceHistory::historyText(bool csv, const QString &imagesDir, int race) const {
    const auto q = [](QString v) {  // CSV: entre comillas, las comillas dobladas
        return QLatin1Char('"') + v.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
    };
    QStringList out;
    if (csv)
        out << QStringList{tr("Date"), tr("Time"), tr("Race"), tr("Sweep"), tr("Race no."), tr("Pilot"),
                           tr("Category"), tr("Channel"), tr("Event"), tr("Details"), tr("From"), tr("Duration (s)")}
                   .join(QLatin1Char(','));
    // CSV: como se apuntaron (cada video flojo tiene su principio en From); texto: por cuando empieza cada uno
    QVector<const RaceEvent *> order;
    for (const RaceEvent &e : events_)
        if (race == 0 || e.race == race) order << &e;
    if (!csv)
        std::stable_sort(order.begin(), order.end(),
                         [this](const RaceEvent *a, const RaceEvent *b) { return startedAt(*a) < startedAt(*b); });
    for (const RaceEvent *ev : order) {
        const RaceEvent &e = *ev;
        // texto: un video flojo o un corte van a su principio; el evento de uno es el de su peor momento (el de la
        // imagen) y el del otro, cuando se le volvio a ver
        const racerec::Episode *ep = csv ? nullptr : episodeOf(e);
        const bool lost = !csv && e.kind == Ev::Lost && e.fromS >= 0;
        const QString since = QStringLiteral("+") + raceTime(ep ? ep->startS : lost ? e.fromS : e.raceS);
        const QString cat = catName(category(e.kind));
        const QString at = e.when.toString(QStringLiteral("HH:mm:ss"));
        QString detail = racerec::detailWithStats(e);
        if (ep) detail = tr("worst moment %1: %2").arg(at, detail);
        if (lost) detail = tr("until %1, when it was seen again").arg(at);
        if (e.kind == Ev::Shot && !imagesDir.isEmpty())
            detail += QStringLiteral(" (%1)").arg(QDir(imagesDir).dirName() + QLatin1Char('/') + shotFile(e));
        // de un corte o un video flojo: de cuando a cuando y cuantos segundos (CSV: en columnas, para una hoja de
        // calculo; texto: al final, "[18:31:48 – 18:32:16, 28 s]")
        QString from, until, secs;
        if (const auto span = eventSpan(e)) {
            const QDateTime start = raceRec(e.race)->start;
            from = start.addMSecs(qint64(span->first * 1000)).toString(QStringLiteral("HH:mm:ss"));
            until = start.addMSecs(qint64(span->second * 1000)).toString(QStringLiteral("HH:mm:ss"));
            secs = QString::number(qRound(span->second - span->first));
        }
        if (csv)
            out << QStringList{e.when.toString(QStringLiteral("yyyy-MM-dd")),
                               e.when.toString(QStringLiteral("HH:mm:ss")), since, QString::number(e.sweep),
                               QString::number(e.race), e.pilot >= 0 ? QString::number(e.pilot + 1) : QString(),
                               q(cat), q(e.channel), q(e.what), q(detail), from, secs}
                       .join(QLatin1Char(','));
        else
            out << QStringLiteral("%1  %2  [%3] %4%5%6%7")
                       .arg(startedAt(e).toString(QStringLiteral("HH:mm:ss")), since.leftJustified(7), cat,
                            e.channel.isEmpty() ? QString() : e.channel + QStringLiteral(": "), e.what,
                            detail.isEmpty() ? QString() : QStringLiteral(" - ") + detail,
                            secs.isEmpty() ? QString()
                                           : QStringLiteral(" [%1 – %2, %3 s]").arg(from, until, secs));
    }
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void RaceHistory::save() {
#ifdef Q_OS_WASM
    // en el navegador, el CSV (en Android se comparte, si no se descarga). Sin imagenes: las saca el RTL8812BU, y
    // aqui solo hay el ESP32-C5
    webSave(historyText(true).toUtf8(), savedName("csv"), "text/csv");
    return;
#endif
    const QString def = QDir::home().filePath(savedName("csv"));
    const QString fn = QFileDialog::getSaveFileName(this, tr("Export race history"), def,
                                                    tr("CSV (*.csv);;Text (*.txt)"));
    if (fn.isEmpty() || !writeExport(fn, 0)) return;
    histHint_->setText(tr("Exported to %1.").arg(QDir::toNativeSeparators(fn)));
}

QString RaceHistory::imagesDir(const QString &fn) {
    // "carrera-20261203-183012-1.csv" -> "carrera-20261203-183012-1-imagenes", al lado
    const QFileInfo fi(fn);
    return fi.dir().filePath(fi.completeBaseName() + QStringLiteral("-imagenes"));
}

bool RaceHistory::writeExport(const QString &fn, int race) {
    QFile f(fn);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        KP_LOGW("carrera: no se puede guardar el historial en %s", qUtf8Printable(fn));
        histHint_->setText(tr("Could not save %1.").arg(QDir::toNativeSeparators(fn)));
        return false;
    }
    // las imagenes, en una carpeta al lado (imagesDir); el historial dice cual es la de cada una
    QString dir;
    bool ok = true;  // lo que no se ha podido escribir: lo dice (no "exportado") y va al log
    const auto mine = [race](const RaceEvent &e) { return e.kind == Ev::Shot && (race == 0 || e.race == race); };
    if (std::any_of(events_.begin(), events_.end(), mine)) {
        dir = imagesDir(fn);
        ok = QDir().mkpath(dir);
        for (const RaceEvent &e : events_) {
            if (!ok || !mine(e)) continue;
            QFile img(QDir(dir).filePath(shotFile(e)));
            if (!img.open(QIODevice::WriteOnly | QIODevice::Truncate) || img.write(e.jpeg) != e.jpeg.size()) {
                KP_LOGW("carrera: no se puede guardar la imagen %s", qUtf8Printable(img.fileName()));
                ok = false;
            }
        }
    }
    const QByteArray text = historyText(!fn.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive), dir, race).toUtf8();
    ok = f.write(text) == text.size() && f.flush() && ok;
    if (!ok) {
        KP_LOGW("carrera: el historial (o sus imagenes) no se ha guardado entero en %s", qUtf8Printable(fn));
        histHint_->setText(tr("Could not save all of %1 (or its pictures).").arg(QDir::toNativeSeparators(fn)));
        return false;
    }
    KP_LOGI("carrera: historial guardado en %s", qUtf8Printable(fn));
    return true;
}
