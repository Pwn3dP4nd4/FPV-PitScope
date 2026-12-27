// ChannelAnalyzer: sus controles, la leyenda, los textos y las formas de pantalla
#include "channel_analyzer.h"
#include "analyzer_parts.h"
#include "spectrum_view.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "app_settings.h"
#include "collapsible.h"
#include "icons.h"
#include "receiver_picker.h"
#include "table_rows.h"
#include "waterfall_view.h"
#include "wrap_label.h"

#include <QActionGroup>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {
// en un movil en horizontal, la columna de la izquierda: la recomendacion y los ajustes plegados (setShape)
constexpr int kLandscapeSideWidth = 240;

constexpr int kLandscapeSpectrumHeight = 230;  // y el espectro, al lado: cabe entero en ~330 px (setShape)

// reglas WiFi por defecto: las de la UE en Europa (UE, EEE, Reino Unido, Suiza), las de EE. UU. fuera
int defaultRegion() {
    static const QLocale::Territory eu[] = {
        QLocale::Spain, QLocale::Portugal, QLocale::France, QLocale::Germany, QLocale::Italy, QLocale::Netherlands,
        QLocale::Belgium, QLocale::Luxembourg, QLocale::Austria, QLocale::Ireland, QLocale::Denmark, QLocale::Sweden,
        QLocale::Finland, QLocale::Poland, QLocale::Czechia, QLocale::Slovakia, QLocale::Slovenia, QLocale::Hungary,
        QLocale::Romania, QLocale::Bulgaria, QLocale::Greece, QLocale::Croatia, QLocale::Estonia, QLocale::Latvia,
        QLocale::Lithuania, QLocale::Malta, QLocale::Cyprus, QLocale::Norway, QLocale::Iceland, QLocale::Liechtenstein,
        QLocale::Switzerland, QLocale::UnitedKingdom};
    const auto t = QLocale::system().territory();
    for (auto e : eu)
        if (e == t) return 0;
    return 1;
}

// Las muestras de la leyenda del analizador (22x12), como se dibuja cada cosa en el espectro
enum class Swatch {
    Area,     // relleno y borde arriba (nivel medio)
    Line,     // linea (pico reciente)
    DashedV,  // discontinua vertical (piloto en el aire)
    Band,     // fondo/franja (WiFi, canal recomendado)
    Wifi,     // red WiFi: su canal (barra) y el resto de su bloque (discontinua)
    Ramp,     // cascada: la escala de color, del suelo (c: el fondo) a rojo (WaterfallView::levelColour)
    Dots,     // cascada: puntos sueltos (un WiFi)
    Pinned,   // canal fijado: franja con bordes y chincheta
    Sweep,    // barra de barrido: recien medido a la derecha, apagandose hacia atras
    Held,     // discontinua horizontal (retencion de picos)
    Compared, // la referencia (discontinua): lo que aparece, relleno; lo que se va, rayado
};

// la marca de canal de la leyenda, como en la grafica (drawMark: su color y, para daltonicos, su forma)
QPixmap markSwatch(Mark m) {
    QPixmap px(22, 12);
    px.fill(Qt::transparent);
    QPainter p(&px);
    drawMark(p, QRectF(9, 1, 5, 10), m);
    return px;
}

QPixmap swatch(Swatch kind, const QColor &c) {
    QPixmap px(22, 12);
    px.fill(Qt::transparent);
    QPainter p(&px);
    switch (kind) {
    case Swatch::Area: {
        QColor f = c;
        f.setAlpha(90);
        p.fillRect(0, 3, 22, 9, f);
        p.setPen(QPen(c, 1.5));
        p.drawLine(0, 3, 22, 3);
        break;
    }
    case Swatch::Line:
        p.setPen(QPen(c, 1.5));
        p.drawLine(0, 6, 22, 6);
        break;
    case Swatch::Held:
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(0, 6, 22, 6);
        break;
    case Swatch::Compared:
        p.fillRect(0, 2, 10, 10, withAlpha(c, 170));
        p.fillRect(12, 2, 10, 10, QBrush(c, Qt::BDiagPattern));
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(0, 1, 22, 1);
        break;
    case Swatch::DashedV:
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(11, 0, 11, 12);
        break;
    case Swatch::Band:
        p.fillRect(0, 0, 22, 12, c);
        break;
    case Swatch::Pinned: {
        QColor f = c;
        f.setAlpha(80);
        p.fillRect(3, 0, 16, 12, f);
        p.setPen(QPen(c, 1.5));
        p.drawLine(QPointF(3, 0), QPointF(3, 12));
        p.drawLine(QPointF(19, 0), QPointF(19, 12));
        drawPin(p, QPointF(11, 11.5), c);
        break;
    }
    case Swatch::Wifi:
        p.setPen(QPen(c, 1, Qt::DashLine));
        p.drawLine(0, 6, 22, 6);
        p.fillRect(7, 4, 8, 4, c);
        break;
    case Swatch::Sweep: {
        QLinearGradient g(0, 0, 20, 0);
        QColor a = c;
        a.setAlpha(50);
        g.setColorAt(0, a);
        g.setColorAt(1, c);
        p.fillRect(0, 4, 20, 5, g);
        p.setPen(QPen(c, 2));
        p.drawLine(QPointF(20.5, 2), QPointF(20.5, 11));
        break;
    }
    case Swatch::Ramp:
        for (int x = 0; x < 22; x++) p.fillRect(x, 1, 1, 10, WaterfallView::levelColour(1 + x * 26.f / 21, c));
        break;
    case Swatch::Dots:
        for (const QPoint d : {QPoint(2, 1), QPoint(12, 3), QPoint(6, 6), QPoint(16, 8), QPoint(3, 10)})
            p.fillRect(d.x(), d.y(), 5, 2, c);
        break;
    }
    return px;
}
}  // namespace

// arriba: el titulo y Empezar; debajo, como va el analisis
QLayout *ChannelAnalyzer::buildHeader() {
    auto *v = new QVBoxLayout;
    v->setSpacing(4);
    auto *row = headRow_ = new QHBoxLayout;
    title_ = makeHeading(kPageTitle);
    startBtn_ = new ActionButton(ActionButton::Action::Start);
    startBtn_->setObjectName(QStringLiteral("start"));
    startBtn_->setEnabled(false);
    startKey_ = pressWith(startBtn_, kStartStopKey);
    connect(startBtn_, &QPushButton::clicked, this, &ChannelAnalyzer::toggle);
    // limpiar las graficas (las dos: espectro y cascada) va con el analisis, al lado de su boton y tan alto como el
    clearBtn_ = new QToolButton;
    clearBtn_->setObjectName(QStringLiteral("clearGraphs"));
    clearBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    // la de Start, no la de la fila: en un movil el titulo se parte en dos lineas y Clear salia alto y estrecho
    clearBtn_->setFixedHeight(kButtonHeight);
    // carrera en curso: se ve en la cabecera, este la pestana que este (en otra, no se notaba). Un estado, no una
    // orden: una etiqueta junto al titulo, con fondo rojo tenue y sin marco (como boton parecia algo que pulsar). Un
    // clic lleva a la pestana de la carrera (eventFilter)
    raceNotice_ = new QLabel;
    raceNotice_->setObjectName(QStringLiteral("raceNotice"));
    raceNotice_->setTextFormat(Qt::RichText);
    raceNotice_->setStyleSheet(QStringLiteral("QLabel#raceNotice { background: %1; border-radius: 10px; "
                                              "padding: 2px 10px; }")
                                   .arg(withAlpha(kAlertColour, 36).name(QColor::HexArgb)));
    raceNotice_->setCursor(Qt::PointingHandCursor);
    raceNotice_->installEventFilter(this);
    raceNotice_->setVisible(false);
    raceNotice_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);  // a la altura del texto, no de la fila
    row->addWidget(title_);
    row->addWidget(raceNotice_, 0, Qt::AlignVCenter);  // en un movil, en otro sitio (placeHeader)
    row->addStretch(1);
    row->addWidget(buildHeat(), 0, Qt::AlignVCenter);  // en un movil, en otro sitio (placeHeat)
    row->addSpacing(8);
    row->addWidget(clearBtn_);
    row->addWidget(startBtn_);
    v->addLayout(row);
    state_ = new QLabel;
    state_->setObjectName(QStringLiteral("state"));  // las pruebas
    state_->setWordWrap(true);
    stateRow_ = new QHBoxLayout;
    stateRow_->addWidget(state_, 1);
    v->addLayout(stateRow_);
    return v;
}

// la respuesta: que canales usar y, debajo, los avisos
QWidget *ChannelAnalyzer::buildAnswer() {
    answerCard_ = new Card;
    auto *v = new QVBoxLayout(answerCard_);
    v->setSpacing(2);
    headline_ = makeHeading(kResult);
    headline_->setObjectName(QStringLiteral("headline"));
    headline_->setTextFormat(Qt::RichText);
    headline_->setWordWrap(true);  // con los pilotos de una manga no cabe en una linea
    summary_ = new QLabel;
    summary_->setObjectName(QStringLiteral("summary"));
    summary_->setWordWrap(true);
    summary_->setTextFormat(Qt::RichText);
    v->addWidget(headline_);
    v->addWidget(summary_);
    return answerCard_;
}

// las bandas a analizar: una casilla por banda y, al lado, el desplegable de sus canales
void ChannelAnalyzer::addBandsPanel(QVBoxLayout *side) {
    bandsTitle_ = new QLabel;
    bandsTitle_->setStyleSheet(QStringLiteral("font-weight:bold;"));
    side->addWidget(bandsTitle_);
    const QString saved = appSettings().value("analyzer/bands", QStringLiteral("ABEFR")).toString();
    excluded_ = appSettings().value("analyzer/excluded").toStringList();
    for (const char *b = kBands; *b; b++) {
        auto *row = new QHBoxLayout;
        auto *c = new QCheckBox;
        c->setChecked(saved.contains(QLatin1Char(*b)));
        connect(c, &QCheckBox::toggled, this, &ChannelAnalyzer::bandsChanged);
        // al lado, el desplegable para quitar canales sueltos de la banda
        auto *btn = new QToolButton;
        btn->setObjectName(QStringLiteral("channels:") + QLatin1Char(*b));  // "channels:R"
        btn->setArrowType(Qt::DownArrow);
        btn->setAutoRaise(true);
        const int band = bandBoxes_.size();
        connect(btn, &QToolButton::clicked, this, [this, band, btn] { showChannelMenu(band, btn); });
        bandBoxes_.push_back(c);
        bandBtns_.push_back(btn);
        row->addWidget(c, 1);
        row->addWidget(btn);
        side->addLayout(row);
    }
}

// cuantos pilotos (analogicos, HDZero), HDZero estrecho, reglas WiFi y memoria
void ChannelAnalyzer::addPilotsPanel(QVBoxLayout *side) {
    pilotsTitle_ = new QLabel;
    pilotsTitle_->setStyleSheet(QStringLiteral("font-weight:bold;"));
    side->addWidget(pilotsTitle_);
    auto *g = new QGridLayout;
    analogLbl_ = new QLabel;
    hdzLbl_ = new QLabel;
    nAnalog_ = new QSpinBox;
    nAnalog_->setObjectName(QStringLiteral("analogCount"));
    nHdz_ = new QSpinBox;
    nHdz_->setObjectName(QStringLiteral("hdzeroCount"));
    nAnalog_->setRange(0, 8);
    nHdz_->setRange(0, 8);
    nAnalog_->setValue(appSettings().value("analyzer/analog", 4).toInt());
    nHdz_->setValue(appSettings().value("analyzer/hdzero", 0).toInt());
    for (QSpinBox *s : {nAnalog_, nHdz_})
        connect(s, &QSpinBox::valueChanged, this, [this] {
            if (heatId_.isEmpty()) {  // con manga se parte de los suyos (applyHeatCounts): los de a mano no se tocan
                appSettings().setValue("analyzer/analog", nAnalog_->value());
                appSettings().setValue("analyzer/hdzero", nHdz_->value());
            }
            recompute();
        });
    g->addWidget(analogLbl_, 0, 0);
    g->addWidget(nAnalog_, 0, 1);
    g->addWidget(hdzLbl_, 1, 0);
    g->addWidget(nHdz_, 1, 1);
    narrow_ = new QCheckBox;
    narrow_->setChecked(appSettings().value("analyzer/narrow", false).toBool());
    connect(narrow_, &QCheckBox::toggled, this, &ChannelAnalyzer::narrowChanged);
    g->addWidget(narrow_, 2, 0, 1, 2);
    regionLbl_ = new QLabel;
    region_ = new QComboBox;
    region_->addItem(QString(), 0);  // UE
    region_->addItem(QString(), 1);  // EE. UU. y otros
    region_->setCurrentIndex(qBound(0, appSettings().value("analyzer/region", defaultRegion()).toInt(), 1));
    connect(region_, &QComboBox::currentIndexChanged, this, &ChannelAnalyzer::regionChanged);
    g->addWidget(regionLbl_, 3, 0);
    g->addWidget(region_, 3, 1);
    memoryLbl_ = new QLabel;
    memory_ = new QComboBox;
    for (int s : {15, 30, 60, 120}) memory_->addItem(QString(), s);
    memory_->setCurrentIndex(qBound(0, memory_->findData(analyzerMemoryS(appSettings())), 3));
    connect(memory_, &QComboBox::currentIndexChanged, this, [this] {
        const int s = memory_->currentData().toInt();
        appSettings().setValue("analyzer/memoryS", s);
        link_->setMemory(s);
    });

    side->addLayout(g);
}

// panel de la izquierda: bandas, pilotos, en el aire y memoria
QWidget *ChannelAnalyzer::buildSide() {
    auto *side = new QVBoxLayout;
    addBandsPanel(side);
    side->addSpacing(8);
    addPilotsPanel(side);
    side->addSpacing(8);
    airTitle_ = new QLabel;
    airTitle_->setStyleSheet(QStringLiteral("font-weight:bold;"));
    {
        auto *row = new QHBoxLayout;
        row->addWidget(airTitle_, 1);
        addPilotBtn_ = new QToolButton;
        addPilotBtn_->setObjectName(QStringLiteral("addPilot"));
        addPilotBtn_->setText(QStringLiteral("+"));
        addPilotBtn_->setPopupMode(QToolButton::InstantPopup);
        addPilotBtn_->setEnabled(false);
        auto *menu = new QMenu(addPilotBtn_);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] { fillAddMenu(menu); });
        addPilotBtn_->setMenu(menu);
        row->addWidget(addPilotBtn_);
        side->addLayout(row);
    }
    air_ = new QListWidget;
    air_->setObjectName(QStringLiteral("onTheAir"));
    air_->setMaximumHeight(110);
    {
        const int h = air_->fontMetrics().height();
        air_->setIconSize(QSize(2 * h, h));  // su estado y, al lado, la chincheta o el termometro (airIcon)
    }
    connect(air_, &QListWidget::itemChanged, this, [this](QListWidgetItem *it) {
        const QString k = it->data(Qt::UserRole).toString();
        mine_.removeAll(k);
        if (it->checkState() == Qt::Checked) mine_ << k;
        recompute();
        // desmarcado y sin verse sale de la lista: despues, no se borra la fila en su propia senal
        QMetaObject::invokeMethod(this, &ChannelAnalyzer::updateAir, Qt::QueuedConnection);
    });
    side->addWidget(air_);
    side->addSpacing(8);
    {
        auto *row = new QHBoxLayout;
        row->addWidget(memoryLbl_);
        row->addWidget(memory_, 1);
        side->addLayout(row);
    }
    receiver_ = new ReceiverPicker(receivers::Task::Analyzer58, "analyzer/receiver");
    receiver_->hide();  // con un C5 enchufado (updateOpen)
    side->addWidget(receiver_);
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    side->addWidget(hint_);
    side->addStretch(1);
    auto *sideW = new QWidget;
    sideW->setLayout(side);
    for (QComboBox *c : {region_, memory_}) c->setSizeAdjustPolicy(QComboBox::AdjustToContents);  // al cambiar de idioma
    sideW->installEventFilter(this);  // otros textos u otra letra: otro ancho (fitSide)
    return sideW;
}

// En compacto, la columna de la grafica arriba (Empezar y la recomendacion se ven al abrir) y los ajustes debajo, a
// todo el ancho: BottomToTop pone el primero (los ajustes) abajo
void ChannelAnalyzer::setShape(ScreenShape shape) {
    const bool on = compact_ = shape != ScreenShape::Desktop;
    const bool landscape = shape == ScreenShape::Landscape;
    retitleGraphs();
    body_->setDirection(shape == ScreenShape::Portrait ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    settings_->setFoldable(on);
    fitSide();
    placeAnswer(landscape);
    // en horizontal, tan alto como cabe debajo de la cabecera (~330 px de pagina): si no, crecia hasta ~370 y el
    // final, con las marcas de los canales, quedaba fuera. La cascada y las pestanas, bajando
    view_->setMinimumHeight(landscape ? kLandscapeSpectrumHeight : SpectrumView::kMinHeight);
    view_->setMaximumHeight(landscape ? kLandscapeSpectrumHeight : QWIDGETSIZE_MAX);
    history_->setCompact(on);
    // encima de las graficas, solo el icono (el texto, en su tooltip): con el texto, en un movil (375 px, 12 pt) los
    // del espectro no caben a lo ancho. Clear, junto al boton del analisis: tampoco cabria con el titulo
    const auto style = on ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
    for (QToolButton *b : {compareBtn_, holdBtn_, exportBtn_, clearBtn_}) b->setToolButtonStyle(style);
    for (const Legend &l : legends_)
        if (l.button) l.button->setToolButtonStyle(style);
    placeHeader(shape);
    placeHeat(shape);
}

// El ancho del panel de ajustes: el de siempre, o lo que pidan sus textos (la letra de la web es mas ancha que la de
// Windows, y a 220 px salian cortados). En un movil, el que haya
void ChannelAnalyzer::fitSide() {
    // un desplegable se deja encoger por debajo de su texto y no contaria; en un movil si, que la columna tiene tope
    for (QComboBox *c : {region_, memory_})
        c->setSizePolicy(compact_ ? QSizePolicy::Preferred : QSizePolicy::Minimum, QSizePolicy::Fixed);
    side_->layout()->activate();  // sin esto, sus filas dan aun las medidas de antes del cambio
    const int w = std::max(kSideWidth, side_->layout()->minimumSize().width());
    side_->setMinimumWidth(compact_ ? 0 : w);
    side_->setMaximumWidth(compact_ ? QWIDGETSIZE_MAX : w);
}

// La recomendacion: encima del espectro o, en un movil en horizontal, en la columna de la izquierda, encima de los
// ajustes plegados. Debajo de todo eso, al espectro le quedaban ~70 px de los ~330 de alto; al lado de el, se ve
void ChannelAnalyzer::placeAnswer(bool left) {
    auto *leftLayout = static_cast<QVBoxLayout *>(leftColumn_->layout());
    leftLayout->removeWidget(answerCard_);
    mainColumn_->removeWidget(answerCard_);
    if (left) leftLayout->insertWidget(0, answerCard_);
    else mainColumn_->insertWidget(0, answerCard_);
    // arriba los dos, y el hueco debajo: si no, la tarjeta crecia y dejaba los ajustes fuera de la vista
    leftLayout->setStretchFactor(settings_, left ? 0 : 1);
    leftColumn_->setMinimumWidth(left ? kLandscapeSideWidth : 0);
    leftColumn_->setMaximumWidth(left ? kLandscapeSideWidth : QWIDGETSIZE_MAX);
}

// La cabecera. La etiqueta de carrera: junto al titulo no cabe en un movil (el titulo se partia y salia una barra
// horizontal); debajo, delante del estado. En horizontal, una sola linea, sin el titulo (la barra de secciones ya
// dice cual es, con su nombre): la etiqueta y el estado, delante de los botones
void ChannelAnalyzer::placeHeader(ScreenShape shape) {
    for (QBoxLayout *row : {static_cast<QBoxLayout *>(headRow_), static_cast<QBoxLayout *>(stateRow_)}) {
        row->removeWidget(raceNotice_);
        row->removeWidget(state_);
    }
    title_->setVisible(shape != ScreenShape::Landscape);
    if (shape == ScreenShape::Landscape) {
        headRow_->insertWidget(1, raceNotice_, 0, Qt::AlignVCenter);
        headRow_->insertWidget(2, state_, 1);
        return;
    }
    stateRow_->addWidget(state_, 1);
    if (shape == ScreenShape::Portrait) stateRow_->insertWidget(0, raceNotice_, 0, Qt::AlignVCenter);
    else headRow_->insertWidget(1, raceNotice_, 0, Qt::AlignVCenter);
}

// la manga: sus pilotos y sus canales, guardados (src/heats.h); elegirla fija esos canales. En la cabecera y no en la
// pestana de la carrera: cambia los fijados, la grafica y la recomendacion, no solo la carrera
QWidget *ChannelAnalyzer::buildHeat() {
    heatBox_ = new QWidget;
    auto *row = new QHBoxLayout(heatBox_);
    row->setContentsMargins(0, 0, 0, 0);
    heatLbl_ = new QLabel;
    row->addWidget(heatLbl_);
    row->addSpacing(4);
    heat_ = new QComboBox;
    heat_->setObjectName(QStringLiteral("heat"));
    // un nombre largo no la ensancha: se corta
    heat_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    heat_->setMinimumContentsLength(12);
    connect(heat_, &QComboBox::currentIndexChanged, this, [this](int i) { chooseHeat(heat_->itemData(i).toString()); });
    heatDot_ = new QLabel;
    heatDot_->setObjectName(QStringLiteral("heatDot"));
    heatState_ = new QLabel;
    heatState_->setObjectName(QStringLiteral("heatState"));
    heatState_->setMinimumWidth(1);  // no impone su ancho a la ventana: en una estrecha se corta
    for (QLabel *l : {heatDot_, heatState_}) l->hide();  // su sitio, segun la pantalla (placeHeat)
    editHeats_ = new QToolButton;
    editHeats_->setObjectName(QStringLiteral("editHeats"));
    connect(editHeats_, &QToolButton::clicked, this, &ChannelAnalyzer::editHeats);
    // pegado al selector: se ve que edita lo que se elige en el
    auto *choose = new QHBoxLayout;
    choose->setSpacing(2);
    choose->addWidget(heat_);
    choose->addWidget(editHeats_);
    row->addLayout(choose);
    // tan altos como Empezar y Limpiar, que van al lado
    for (QWidget *w : {static_cast<QWidget *>(heat_), static_cast<QWidget *>(editHeats_)}) w->setFixedHeight(kButtonHeight);
    row->insertWidget(0, heatDot_);
    row->insertWidget(1, heatState_);
    return heatBox_;
}

// En la linea del titulo; en un movil no cabe: en vertical, en su propia linea; en horizontal, en la columna de la
// izquierda, debajo de la respuesta (placeAnswer) y sin su etiqueta
void ChannelAnalyzer::placeHeat(ScreenShape shape) {
    auto *page = static_cast<QVBoxLayout *>(layout());
    auto *left = static_cast<QVBoxLayout *>(leftColumn_->layout());
    for (QBoxLayout *l : {static_cast<QBoxLayout *>(headRow_), static_cast<QBoxLayout *>(page),
                          static_cast<QBoxLayout *>(left)})
        l->removeWidget(heatBox_);
    if (shape == ScreenShape::Desktop) headRow_->insertWidget(headRow_->indexOf(clearBtn_), heatBox_, 0, Qt::AlignVCenter);
    else if (shape == ScreenShape::Portrait) page->insertWidget(1, heatBox_, 0, Qt::AlignLeft);
    else left->insertWidget(1, heatBox_, 0, Qt::AlignLeft);
    // el estado de RotorHazard sale y se va: en el extremo donde sobra sitio, para que no mueva los controles
    auto *row = static_cast<QHBoxLayout *>(heatBox_->layout());
    for (QLabel *l : {heatDot_, heatState_}) row->removeWidget(l);
    const int at = shape == ScreenShape::Desktop ? 0 : row->count();
    row->insertWidget(at, heatDot_);
    row->insertWidget(at + 1, heatState_);
    heatLbl_->setVisible(shape != ScreenShape::Landscape);
    showHeatState();
}

// en un movil la palabra no cabe: solo el circulo
void ChannelAnalyzer::showHeatState() {
    const bool on = heatId_ == kRotorHazardHeat;
    heatDot_->setVisible(on);
    heatState_->setVisible(on && !compact_);
}

// leyenda: muestra dibujada + texto, en dos columnas (espectro | marcas de canal)
// una muestra de leyenda (su dibujo, que se rehace al cambiar los colores: redrawSwatches) y su texto al lado
void ChannelAnalyzer::addSwatch(QGridLayout *lg, int row, int col, std::function<QPixmap()> draw, const char *name) {
    auto *ic = new QLabel;
    if (name) ic->setObjectName(QLatin1String(name));  // las pruebas
    ic->setPixmap(draw());
    swatches_.push_back({ic, std::move(draw)});
    auto *t = new WrapLabel;
    legendText_.push_back(t);
    lg->addWidget(ic, row, col);
    lg->addWidget(t, row, col + 1);
}

namespace {
QGridLayout *legendGrid(QWidget *box) {
    auto *lg = new QGridLayout(box);
    lg->setContentsMargins(0, 2, 0, 2);
    lg->setHorizontalSpacing(6);
    lg->setVerticalSpacing(1);
    return lg;
}
}  // namespace

// la del espectro: lo que se dibuja | las marcas de canal, en dos columnas
QWidget *ChannelAnalyzer::buildSpectrumLegend() {
    auto *box = new QWidget;
    QGridLayout *lg = legendGrid(box);
    const auto add = [&](int row, int col, std::function<QPixmap()> draw, const char *name = nullptr) {
        addSwatch(lg, row, col, std::move(draw), name);
    };
    for (int c : {0, 3}) {
        auto *h = new QLabel;
        QFont f = h->font();
        f.setBold(true);
        h->setFont(f);
        legendText_.push_back(h);
        lg->addWidget(h, 0, c, 1, 2);
    }
    QColor wifi = withAlpha(kBurstColour, 70), recA = kAnalogColour, recH = kHdzColour;
    recA.setAlpha(60);
    recH.setAlpha(60);
    const auto fixed = [](Swatch kind, QColor c) { return [kind, c] { return swatch(kind, c); }; };
    add(1, 0, [box] { return swatch(Swatch::Area, box->palette().color(QPalette::Highlight)); });
    add(2, 0, [box] { return swatch(Swatch::Line, box->palette().color(QPalette::Text)); });
    add(3, 0, fixed(Swatch::Line, kPeakColour));
    add(4, 0, fixed(Swatch::Band, wifi));
    add(5, 0, [] { return swatch(Swatch::DashedV, badColour()); });
    add(1, 3, [] { return markSwatch(Mark::Good); }, "swatchClean");
    add(2, 3, [] { return markSwatch(Mark::Warn); }, "swatchSome");
    add(3, 3, [] { return markSwatch(Mark::Bad); }, "swatchBusy");
    add(4, 3, fixed(Swatch::Band, recA));
    add(5, 3, fixed(Swatch::Band, recH));
    add(6, 0, fixed(Swatch::Wifi, kWifiSeenColour));
    add(6, 3, fixed(Swatch::Pinned, kAnalogColour));
    add(7, 0, fixed(Swatch::Sweep, kSweepColour));
    add(8, 0, fixed(Swatch::Held, kHoldColour));
    add(9, 0, [] {  // VTX desviado de su canal (drawAir): la zona de desvio y el termometro
        QPixmap px(22, 12);
        px.fill(Qt::transparent);
        QPainter p(&px);
        drawDriftZone(p, QRectF(0.75, 0, 8, 12));
        p.drawPixmap(10, 0, icons::make(icons::Kind::Heat, warnColour()).pixmap(12, 12));
        return px;
    });
    add(10, 0, fixed(Swatch::Compared, kReferenceColour));
    lg->setColumnMinimumWidth(2, 24);
    lg->setColumnStretch(5, 1);
    return box;
}

// la de la cascada: su escala de color, lo que dibujan un VTX y un WiFi, y los bordes de los canales fijados
QWidget *ChannelAnalyzer::buildWaterfallLegend() {
    auto *box = new QWidget;
    QGridLayout *lg = legendGrid(box);
    addSwatch(lg, 0, 0, [box] { return swatch(Swatch::Ramp, box->palette().color(QPalette::Base)); });
    addSwatch(lg, 1, 0, [] { return swatch(Swatch::Dots, badColour()); });
    addSwatch(lg, 2, 0, [] { return swatch(Swatch::DashedV, kAnalogColour); });
    lg->setColumnStretch(1, 1);
    return box;
}

// pestana Recomendacion: los canales recomendados y los fijados
QWidget *ChannelAnalyzer::buildAdvicePage() {
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(4, 4, 4, 4);
    table_ = new QTreeWidget;
    table_->setObjectName(QStringLiteral("advice"));
    table_->setRootIsDecorated(false);
    table_->setColumnCount(7);
    table_->header()->setStretchLastSection(true);
    showRows(table_, 8);
    connect(table_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int col) {
        if (col != 0) return;
        const QString name = it->data(0, Qt::UserRole).toString();
        const bool hdz = it->data(0, Qt::UserRole + 1).toBool();
        const bool want = it->checkState(0) == Qt::Checked;
        // recompute() rehace la tabla: fuera de la senal de este elemento
        QTimer::singleShot(0, this, [this, name, hdz, want] {
            if (want != isPinned(name, hdz)) togglePin(name, hdz);
        });
    });
    v->addWidget(table_, 1);
    auto *r = new QHBoxLayout;
    pinHint_ = new QLabel;
    pinHint_->setWordWrap(true);
    r->addWidget(pinHint_, 1);
    unpinBtn_ = new QPushButton;
    connect(unpinBtn_, &QPushButton::clicked, this, [this] { setPins({}); });
    r->addWidget(unpinBtn_);
    v->addLayout(r);
    return page;
}

// pestana Carrera: arriba los controles; debajo, a todo lo ancho, lo que pasa (o que hacer); luego la tabla y las
// recomendaciones de mover
QWidget *ChannelAnalyzer::buildRacePage() {
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(4, 4, 4, 4);
    v->addLayout(buildRaceRow());
    raceState_ = new QLabel;
    raceState_->setObjectName(QStringLiteral("raceState"));
    raceState_->setWordWrap(true);
    v->addWidget(raceState_);
    raceTable_ = new QTreeWidget;
    raceTable_->setObjectName(QStringLiteral("raceTable"));
    raceTable_->setRootIsDecorated(false);
    raceTable_->setColumnCount(8);
    raceTable_->header()->setStretchLastSection(true);
    showRows(raceTable_, 8);
    raceTable_->setSelectionMode(QAbstractItemView::NoSelection);
    // clic derecho en una fila: aplicar solo la recomendacion de ese canal
    raceTable_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(raceTable_, &QWidget::customContextMenuRequested, this, &ChannelAnalyzer::raceTableMenu);
    v->addWidget(raceTable_, 1);
    auto *r = new QHBoxLayout;
    raceAdvice_ = new QLabel;
    raceAdvice_->setObjectName(QStringLiteral("raceAdvice"));
    raceAdvice_->setWordWrap(true);
    raceAdvice_->setTextFormat(Qt::RichText);
    r->addWidget(raceAdvice_, 1);
    applyBtn_ = new QPushButton;
    applyBtn_->setObjectName(QStringLiteral("apply"));
    applyBtn_->setVisible(false);
    connect(applyBtn_, &QPushButton::clicked, this, [this] { applyMoves(moves_); });
    r->addWidget(applyBtn_);
    v->addLayout(r);
    return page;
}

// un solo boton para empezar y parar la carrera; su desplegable elige como empieza (ya, o sola cuando estan en el
// aire los pilotos elegidos: 0 = todos los fijados) y si para sola cuando todos han aterrizado. Al lado, cuantos
// pilotos, solo si se espera a ellos
// en vivo o el historial. En la esquina de las pestanas: en una fila de la pagina, le quitaba alto a las tablas
QWidget *ChannelAnalyzer::buildRaceSwitch() {
    auto *box = new QWidget;
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 2);
    row->setSpacing(2);
    auto *which = new QButtonGroup(box);
    liveBtn_ = new QToolButton;
    liveBtn_->setObjectName(QStringLiteral("raceLive"));
    historyBtn_ = new QToolButton;
    historyBtn_->setObjectName(QStringLiteral("raceHistory"));
    for (QToolButton *b : {liveBtn_, historyBtn_}) {
        b->setCheckable(true);
        b->setStyleSheet(checkedButtonStyle());
        which->addButton(b);
        row->addWidget(b);
    }
    liveBtn_->setChecked(true);
    connect(historyBtn_, &QToolButton::toggled, this, [this](bool on) { raceViews_->setCurrentIndex(on ? 1 : 0); });
    return box;
}

QHBoxLayout *ChannelAnalyzer::buildRaceRow() {
    auto *row = new QHBoxLayout;
    raceBtn_ = new ActionButton(ActionButton::Action::Start, ActionButton::Size::Slim);
    raceBtn_->setObjectName(QStringLiteral("race"));
    connect(raceBtn_, &QPushButton::clicked, this, &ChannelAnalyzer::raceButtonClicked);
    auto *menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    auto *how = new QActionGroup(menu);
    startNow_ = menu->addAction(QString());
    startNow_->setObjectName(QStringLiteral("raceNow"));
    startWhenUp_ = menu->addAction(QString());
    startWhenUp_->setObjectName(QStringLiteral("racePilots"));
    for (QAction *a : {startNow_, startWhenUp_}) {
        a->setCheckable(true);
        how->addAction(a);
    }
    (appSettings().value("analyzer/raceStartWhenUp", false).toBool() ? startWhenUp_ : startNow_)->setChecked(true);
    connect(startWhenUp_, &QAction::toggled, this, [this](bool on) {
        appSettings().setValue("analyzer/raceStartWhenUp", on);
        updateRace();
    });
    menu->addSeparator();
    autoStop_ = menu->addAction(QString());
    autoStop_->setCheckable(true);
    autoStop_->setChecked(appSettings().value("analyzer/raceAutoStop", true).toBool());
    connect(autoStop_, &QAction::toggled, this, [](bool on) { appSettings().setValue("analyzer/raceAutoStop", on); });
    raceMenuBtn_ = new ActionMenuButton(raceBtn_, menu);
    raceMenuBtn_->setObjectName(QStringLiteral("raceMode"));
    row->setSpacing(1);  // boton y desplegable, juntos: se ven como uno (1 px, la raya entre los dos)
    row->addWidget(raceBtn_);
    row->addWidget(raceMenuBtn_);
    row->addSpacing(12);
    armLbl_ = new QLabel;
    row->addWidget(armLbl_);
    row->addSpacing(4);
    armCount_ = new AllSpinBox;
    armCount_->setObjectName(QStringLiteral("armCount"));
    // guardado: 0 = todos. El rango (1..fijados) lo pone updateRaceControls
    const int saved = appSettings().value("analyzer/raceAutoPilots", 0).toInt();
    armWanted_ = std::max(0, saved);
    armCount_->setRange(1, 16);
    armCount_->setValue(armWanted_ == 0 ? 16 : armWanted_);
    connect(armCount_, &QSpinBox::valueChanged, this, [this](int v) {
        armWanted_ = v >= armCount_->maximum() ? 0 : v;
        appSettings().setValue("analyzer/raceAutoPilots", armWanted_);
        updateRace();
    });
    row->addWidget(armCount_);
    row->addStretch(1);
    return row;
}

void ChannelAnalyzer::retranslate() {
    title_->setText(tr("5.8 GHz channels"));
    historyElsewhere_->setText(tr("The history is open in a window of its own."));
    historyBack_->setText(tr("Bring it back here"));
    if (historyWin_) historyWin_->setWindowTitle(historyTitle());
    bandsTitle_->setText(tr("Bands to analyse"));
    updateBandTexts();
    pilotsTitle_->setText(tr("Pilots flying together"));
    analogLbl_->setText(tr("Analog"));
    hdzLbl_->setText(QStringLiteral("HDZero"));
    narrow_->setText(tr("HDZero narrow mode"));
    regionLbl_->setText(tr("WiFi rules"));
    region_->setItemText(0, tr("Europe"));
    region_->setItemText(1, tr("USA and others"));
    region_->setToolTip(tr("Which 5 GHz WiFi channels exist where you fly, and how wide a network on each one can "
                           "be (in Europe, channels 144 and 169-177 do not exist)."));
    memoryLbl_->setText(tr("Remember"));
    for (int i = 0; i < memory_->count(); i++)
        memory_->setItemText(i, tr("last %1 s").arg(memory_->itemData(i).toInt()));
    memory_->setToolTip(tr("How many recent seconds the graph and the advice average. Fewer: it follows changes "
                           "faster but is noisier. More: steadier, slower to forget."));
    narrow_->setToolTip(tr("HDZero in narrow mode takes about 17 MHz instead of 27: more of them fit."));
    airTitle_->setText(tr("On the air (tick yours)"));
    addPilotBtn_->setToolTip(tr("Add one of your pilots without seeing it yet (while analysing)"));
    air_->setToolTip(tr("Pilots the analyzer has seen. Those on a pinned channel are already yours. Tick the other "
                        "ones that are yours: their channel is not treated as taken and the advice may give them "
                        "another one."));
    updateStartButton();
    hint_->setText(tr("Anything on the air is treated as taken, unless it is on a pinned channel or you tick it "
                      "in the list (only for this analysis). It averages the last seconds (Remember). No video "
                      "while it runs."));
    state_->setToolTip(tr("How many times it has gone over the band. The graph and the advice average only the last "
                          "seconds (Remember)."));
    retranslateLegend();
    settings_->setTitle(tr("Bands, pilots and on the air"));
    table_->setHeaderLabels({QString(), tr("System"), tr("Channel"), tr("MHz"), tr("Interference"), tr("Bursts"),
                             tr("Notes")});
    table_->headerItem()->setToolTip(0, tr("Tick to pin the channel you have given to a pilot: it stays in every "
                                           "analysis and the advice only chooses the rest."));
    table_->headerItem()->setToolTip(4, tr("Average interference level across the channel width, in dB above the noise floor."));
    table_->headerItem()->setToolTip(5, tr("Share of the time the channel is hit by intermittent signals (WiFi and similar): they come and go, much stronger than the average, which hides them. 0% = nothing intermittent."));
    tabs_->setTabText(0, tr("Channels"));
    tabs_->setTabText(1, tr("Race"));
    liveBtn_->setText(tr("Live"));
    unpinBtn_->setText(tr("Unpin all"));
    startNow_->setText(tr("Start race now"));
    startNow_->setToolTip(tr("During the race, keeps sweeping and follows each pinned channel: its pilot's signal, "
                             "dropouts, other signals on top of it and interference. Pilots on pinned channels count "
                             "as yours. Suggests a move if a pilot would clearly do better on another free channel."));
    startWhenUp_->setText(tr("Start when the pilots are up"));
    startWhenUp_->setToolTip(tr("Starts the analysis if needed and waits: race tracking starts by itself as soon as "
                                "the chosen number of pilots are on the air on their pinned channels. Press again to "
                                "cancel."));
    raceMenuBtn_->setToolTip(tr("How the race starts, and whether it stops by itself"));
    armLbl_->setText(tr("Pilots:"));
    heatLbl_->setText(tr("Heat:"));
    if (heat_->count() > 0) heat_->setItemText(0, tr("Analysis mode"));
    heat_->setToolTip(tr("A saved group of pilots with their channels: choosing one pins its channels, each with "
                         "its pilot's name."));
    editHeats_->setText(tr("Edit heats"));  // no se ve (solo el lapiz): para los lectores de pantalla
    editHeats_->setToolTip(tr("Edit the pilots and heats: names, and which channel each pilot flies in each heat."));
    static_cast<AllSpinBox *>(armCount_)->setAllText(tr("all"));
    armCount_->setToolTip(tr("How many pilots on their pinned channels start the race (all = every pinned channel)."));
    autoStop_->setText(tr("Stop when all have landed"));
    autoStop_->setToolTip(tr("Stops race tracking by itself when no pinned pilot has been seen for about a minute "
                             "and a half (VTXs off). A pilot that leaves its VTX on after landing keeps it going."));
    updateHistoryTab(history_->eventCount());
    applyBtn_->setText(tr("Apply"));
    applyBtn_->setToolTip(tr("Pins the new channel instead of the old one (tell the pilot to change it). The other "
                             "channels keep their history."));
    // la 2 y la 7 cambian con la carrera (raceColumns, en updateRace)
    raceTable_->setHeaderLabels({tr("Channel"), tr("MHz"), QString(), tr("Dropouts"), tr("Intruders"),
                                 tr("Interference"), tr("Quality"), QString()});
    raceTable_->headerItem()->setToolTip(3, tr("Sweeps in which its pilot was missing, between the first and the "
                                               "last time it was seen (take-off and landing do not count)."));
    raceTable_->headerItem()->setToolTip(4, tr("Share of the sweeps in which someone else's signal overlapped its "
                                               "channel."));
    raceTable_->headerItem()->setToolTip(5, tr("Average interference on its channel with its pilot's own signal "
                                               "removed. Interference right under the carrier of a pilot that is "
                                               "transmitting cannot be seen."));
    raceTable_->headerItem()->setToolTip(6, tr("Estimate of its video in dB (higher is better): the worst SNR minus "
                                               "what the channel and the dropouts take away. The worst one is "
                                               "highlighted."));
    recompute();
    updateRace();
}

// los textos de la leyenda, en el orden de buildLegend
void ChannelAnalyzer::retranslateLegend() {
    const QStringList t{tr("Spectrum"), tr("Channel marks"),
                        tr("Average level over the noise floor"), tr("Now: the last sweep alone"),
                        tr("Strongest recent burst"),
                        tr("Bursty interference (WiFi)"), tr("Pilot already on the air"),
                        tr("Clean"), tr("Some interference"), tr("Busy or noisy"),
                        tr("Recommended analog channel"), tr("Recommended HDZero channel"),
                        tr("WiFi seen (dashed: rest of its block while its width is unknown)"),
                        tr("Pinned channel (right-click a mark to pin)"),
                        tr("Sweep: just measured (bright), fading until the next pass"),
                        tr("Max hold: the highest level seen at each frequency"),
                        tr("VTX off its channel, from the channel to where it is (it may be overheating)"),
                        tr("Compare: the reference; filled, what has appeared since; hatched, what has gone"),
                        // la de la cascada
                        tr("Strongest moment of each sweep, newest on top (faint blue the floor, red a nearby VTX)"),
                        tr("A continuous band is a VTX; scattered dots, a WiFi (in most rows: with traffic)"),
                        tr("Dashed: the edges of a pinned channel")};
    for (int i = 0; i < legendText_.size() && i < t.size(); i++) legendText_[i]->setText(t[i]);
    retitleGraphs();
    holdBtn_->setText(tr("Max hold"));
    holdBtn_->setToolTip(tr("Keep the highest level seen at each frequency, to catch signals that come and go. "
                            "Click again to stop; turning it on or starting the analysis starts it afresh."));
    compareBtn_->setText(tr("Compare"));
    compareBtn_->setToolTip(tr("See what has changed since a moment you choose, for example before and after the pilots "
                               "arrive. Click now to keep the average as it is; from then on, what appears is filled "
                               "and what goes is hatched. It stays when you clear the graphs or start another "
                               "analysis. Click again to stop."));
    exportBtn_->setText(tr("Export..."));
    exportCsvAct_->setText(tr("Data (CSV)"));
    exportPngAct_->setText(tr("Picture of the graph (PNG)"));
    shareAct_->setText(tr("Share measurement..."));
    updateGraphButtons();
    clearBtn_->setText(tr("Clear"));
    updateClearButton();
    for (const Legend &l : legends_) {
        l.button->setText(tr("Legend"));
        l.button->setToolTip(tr("What each colour and mark on the graph means"));
    }
}

// los titulos de las graficas: en un movil la frase no cabe (se cortaba a media palabra); ahi el nombre y la frase en
// su tooltip, como el texto de los botones de la linea
void ChannelAnalyzer::retitleGraphs() {
    const QString spectrum = tr("Spectrum: level over the noise floor, and the channels");
    const QString waterfall = tr("Waterfall: one row per sweep, newest on top");
    spectrumTitle_->setText(compact_ ? tr("Spectrum") : spectrum);
    spectrumTitle_->setToolTip(compact_ ? spectrum : QString());
    waterfallBox_->setTitle(compact_ ? tr("Waterfall") : waterfall, compact_ ? waterfall : QString());
}

// el boton de una leyenda (que la abre y la cierra: hundido mientras esta abierta)
QToolButton *ChannelAnalyzer::legendButton(size_t i, const char *name) {
    auto *b = legends_[i].button = new QToolButton;
    b->setObjectName(QLatin1String(name));
    b->setCheckable(true);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);  // el icono, del color del tema: tintIcons
    connect(b, &QToolButton::toggled, this, [this, i](bool on) { showLegend(i, on); });
    return b;
}

// la leyenda, cerrada, encima de graph cuando se abra; un clic en ella la cierra y sigue a graph si cambia de tamano
void ChannelAnalyzer::legendBox(size_t i, const char *name, QWidget *content, QWidget *graph) {
    Legend &l = legends_[i];
    l.graph = graph;
    l.box = new QFrame(this);
    l.box->setObjectName(QLatin1String(name));
    l.box->setFrameShape(QFrame::StyledPanel);
    l.box->setAutoFillBackground(true);
    auto *v = new QVBoxLayout(l.box);
    v->setContentsMargins(10, 6, 10, 6);
    v->addWidget(content);
    l.box->hide();
    l.box->installEventFilter(this);
    graph->installEventFilter(this);
    tintIcons();
}

void ChannelAnalyzer::showLegend(size_t i, bool on) {
    const Legend &l = legends_[i];
    if (on) placeLegend(l);
    l.box->setVisible(on);
    if (on) l.box->raise();
}

// encima de su grafica y de su ancho; si sus textos no caben en su alto, baja algo mas. Con la grafica plegada (la
// cascada), justo debajo de su boton y del ancho del espectro
void ChannelAnalyzer::placeLegend(const Legend &l) {
    const bool shown = l.graph->isVisible();
    const int w = shown ? l.graph->width() : view_->width();
    const int x = (shown ? l.graph : view_)->mapTo(this, QPoint(0, 0)).x();
    const int y = shown ? l.graph->mapTo(this, QPoint(0, 0)).y()
                        : l.button->mapTo(this, QPoint(0, l.button->height())).y();
    const int h = l.box->hasHeightForWidth() ? l.box->heightForWidth(w) : l.box->sizeHint().height();
    l.box->setGeometry(QRect(QPoint(x, y), QSize(w, std::max(h, shown ? l.graph->height() : 0))));
}

// el fondo de las leyendas: el de la grafica, casi opaco (se entreve la grafica debajo), y el icono de sus botones;
// del tema que haya
void ChannelAnalyzer::tintIcons() {
    const QColor c = palette().color(QPalette::ButtonText);
    holdBtn_->setIcon(icons::make(icons::Kind::Hold, c, palette().color(QPalette::HighlightedText)));
    compareBtn_->setIcon(icons::make(icons::Kind::Compare, c, palette().color(QPalette::HighlightedText)));
    exportBtn_->setIcon(icons::make(icons::Kind::Save, c));
    clearBtn_->setIcon(icons::make(icons::Kind::Clear, c));
    editHeats_->setIcon(icons::make(icons::Kind::Edit, c));
    for (const Legend &l : legends_) {
        if (l.button) l.button->setIcon(icons::make(icons::Kind::Legend, c));
        if (!l.box) continue;
        QPalette p = l.box->palette();
        p.setColor(QPalette::Window, withAlpha(palette().color(QPalette::Base), 235));
        l.box->setPalette(p);
    }
}

void ChannelAnalyzer::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    if (e->type() == QEvent::PaletteChange) {  // otro tema
        redrawSwatches();
        tintIcons();
    }
    QWidget::changeEvent(e);
}

void ChannelAnalyzer::redrawSwatches() {
    for (const auto &[label, draw] : swatches_) label->setPixmap(draw());
}

void ChannelAnalyzer::refreshColours() {
    redrawSwatches();
    recompute();
    updateRace();
    update();  // las graficas toman los colores al pintar
}

QWidget *ChannelAnalyzer::buildHistoryPage() {
    history_ = new RaceHistory;
    history_->setObjectName(QStringLiteral("history"));
    connect(history_, &RaceHistory::eventsChanged, this, &ChannelAnalyzer::updateHistoryTab);
    connect(history_, &RaceHistory::clearRequested, this, [this] {
        history_->clear(auto_.running());
        evidence_.forgetImages();  // sus imagenes se han ido: la siguiente de un empeoramiento abierto vuelve a valer
    });
    connect(history_, &RaceHistory::windowToggled, this,
            [this] { setHistoryInWindow(!historyWin_ || !historyWin_->isVisible()); });
    historyPage_ = new QStackedWidget;
    historyHost_ = new QWidget;
    auto *hv = new QVBoxLayout(historyHost_);
    hv->setContentsMargins(0, 0, 0, 0);
    hv->addWidget(history_);
    historyPage_->addWidget(historyHost_);
    auto *away = new QWidget;
    auto *av = new QVBoxLayout(away);
    historyElsewhere_ = new QLabel;
    historyElsewhere_->setObjectName(QStringLiteral("historyElsewhere"));
    historyElsewhere_->setWordWrap(true);
    av->addWidget(historyElsewhere_);
    historyBack_ = new QPushButton;
    historyBack_->setObjectName(QStringLiteral("historyBack"));
    connect(historyBack_, &QPushButton::clicked, this, [this] { setHistoryInWindow(false); });
    av->addWidget(historyBack_, 0, Qt::AlignLeft);
    av->addStretch(1);
    historyPage_->addWidget(away);
    return historyPage_;
}
