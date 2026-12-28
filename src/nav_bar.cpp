#include "nav_bar.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "app_settings.h"
#include "icons.h"

#include <QButtonGroup>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QSpacerItem>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int kWide = 168, kNarrow = 52;
constexpr int kEdge = 6, kRowEdge = 3;  // los margenes; en fila (abajo, en un movil), arriba y abajo
// a los lados del texto; en fila, el minimo (si sobra ancho se reparte): con el enchufe, "5.8 GHz" no cabia en un movil
constexpr int kPad = 8, kRowPad = 2;
constexpr int kGap = 2;       // entre botones; en fila, ninguno
constexpr int kRowPlug = 32;  // el ancho del enchufe en fila: con el dedo
constexpr int kToggleGap = 8;  // entre el boton de plegar, la raya de debajo y las secciones
const char *const kCollapsedKey = "nav/collapsed";
const char *const kNames[kSections] = {"nav:channels", "nav:elrs", "nav:video"};
constexpr icons::Kind kIcons[kSections] = {icons::Kind::Bars, icons::Kind::Antenna, icons::Kind::Video};

// con la paleta, como la hoja de los temas propios (src/theme.cpp): vale tambien con el del sistema
const char kSheet[] = R"(
QToolButton { border: none; border-radius: %1px; padding: 7px %2px; }
QToolButton:hover { background: palette(midlight); }
QToolButton:focus { border: 1px solid palette(highlight); }
QToolButton:checked { background: palette(highlight); color: palette(highlighted-text); }
#navToggle { background: palette(button); border: 1px solid palette(mid); padding: 6px 7px; }
#navToggle:hover, #navToggle:focus { border-color: palette(highlight); }
)";
}  // namespace

NavBar::NavBar(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("nav"));
    setStyleSheet(QString::fromLatin1(kSheet).arg(kButtonRadius).arg(kPad));
    auto *v = layout_ = new QVBoxLayout(this);
    v->setContentsMargins(kEdge, kEdge, kEdge, kEdge);
    v->setSpacing(kGap);
    const auto addButton = [this, v](const char *name) {
        auto *b = new QToolButton;
        b->setObjectName(QString::fromLatin1(name));
        b->setIconSize(QSize(kButtonIcon, kButtonIcon));
        b->setFixedHeight(kButtonHeight);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setFocusPolicy(Qt::TabFocus);  // con un clic, el foco (y las teclas) se queda donde estaba
        v->addWidget(b);
        return b;
    };
    const auto addTitle = [this, v] {
        auto *l = new QLabel;
        l->setForegroundRole(QPalette::PlaceholderText);
        l->setContentsMargins(8, 8, 0, 2);
        v->addWidget(l);
        return l;
    };
    toggle_ = addButton("navToggle");
    toggle_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);  // como los iconos con la barra plegada
    toggleGap_ = new QSpacerItem(0, 2 * kToggleGap, QSizePolicy::Minimum, QSizePolicy::Fixed);
    v->addSpacerItem(toggleGap_);  // en medio, la raya (paintEvent)
    auto *group = new QButtonGroup(this);  // una seccion elegida, siempre
    const auto addSection = [&](Section s) {
        QToolButton *b = addButton(kNames[size_t(s)]);
        b->setCheckable(true);
        group->addButton(b);
        buttons_[size_t(s)] = b;
        connect(b, &QToolButton::clicked, this, [this, s] { emit chosen(s); });
        // Ctrl+1, 2, 3, en el orden de Section; sin RTL8812BU, ELRS esta escondido y su tecla no hace nada
        keys_[size_t(s)] = pressWith(b, QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + int(s))));
    };
    analyseTitle_ = addTitle();  // primero los analizadores: son la funcion principal de la app
    addSection(Section::Channels);
    addSection(Section::Elrs);
    receiveTitle_ = addTitle();
    addSection(Section::Video);
    stretchAt_ = v->count();  // el hueco entre las secciones y el enchufe (en fila, ninguno: setShape)
    v->addStretch(1);
    radios_ = addButton("nav:radios");
    connect(radios_, &QToolButton::clicked, this,
            [this] { emit radiosAsked(radios_->mapToGlobal(QPoint(0, 0))); });

    connect(toggle_, &QToolButton::clicked, this, [this] {
        appSettings().setValue(kCollapsedKey, !collapsed_);
        setCollapsed(!collapsed_);
    });
    connect(group, &QButtonGroup::buttonToggled, this, &NavBar::updateIcons);
    setCollapsed(appSettings().value(kCollapsedKey, false).toBool());
    retranslate();
    setCurrent(Section::Video);
    updateIcons();
}

void NavBar::setCurrent(Section s) { button(s)->setChecked(true); }

void NavBar::setMeasuring(std::optional<Section> s) {
    measuring_ = s;
    updateTips();
    updateIcons();
}

void NavBar::hideSection(Section s) {
    button(s)->hide();
    setCollapsed(collapsed_);  // el titulo de su grupo
}

void NavBar::setAdapterOpen(bool open) {
    adapterOpen_ = open;
    radios_->setVisible(open);
}

void NavBar::setShape(ScreenShape s) {
    if (s == shape_) return;
    shape_ = s;
    const bool row = s == ScreenShape::Portrait;
    setStyleSheet(QString::fromLatin1(kSheet).arg(kButtonRadius).arg(row ? kRowPad : kPad));
    layout_->setDirection(row ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    toggle_->setVisible(desktop());
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    // en fila, los botones del mismo ancho y repartiendose la barra (cada uno media lo de su texto, con huecos al
    // lado), y poco margen: es lo ultimo de la pantalla
    for (QToolButton *b : buttons_) {
        b->setSizePolicy(row ? QSizePolicy::Ignored : QSizePolicy::Expanding, QSizePolicy::Fixed);
        layout_->setStretchFactor(b, row ? 1 : 0);
    }
    layout_->setStretch(stretchAt_, row ? 0 : 1);
    radios_->setMinimumWidth(row ? kRowPlug : 0);
    radios_->setSizePolicy(row ? QSizePolicy::Fixed : QSizePolicy::Expanding, QSizePolicy::Fixed);
    // lo que en fila esta vacio no deja hueco: debajo del boton de plegar (oculto)
    toggleGap_->changeSize(0, desktop() ? 2 * kToggleGap : 0, QSizePolicy::Minimum, QSizePolicy::Fixed);
    const int edge = row ? kRowEdge : kEdge;
    layout_->setContentsMargins(edge, edge, edge, edge);
    layout_->setSpacing(row ? 0 : kGap);
    if (row) setFixedHeight(kButtonHeight + 2 * kRowEdge);
    setCollapsed(collapsed_);
}

void NavBar::setCollapsed(bool on) {
    collapsed_ = on;
    // en fila, con su nombre al lado: hay ancho (son dos o tres) y en un movil no hay ayuda al pasar el raton. En
    // horizontal, debajo del icono y en dos lineas, para que la columna sea estrecha: en una, con la letra del
    // navegador (12 pt), "5.8 GHz channels" la hacia de ~170 px
    const bool rail = shape_ == ScreenShape::Landscape;
    const bool icons = on && desktop();
    for (int i = 0; i < kSections; i++) {
        QToolButton *b = buttons_[size_t(i)];
        b->setToolButtonStyle(icons  ? Qt::ToolButtonIconOnly
                              : rail ? Qt::ToolButtonTextUnderIcon
                                     : Qt::ToolButtonTextBesideIcon);
        b->setText(rail                               ? twoLines(names_[size_t(i)])
                   : shape_ == ScreenShape::Portrait ? shortNames_[size_t(i)]
                                                     : names_[size_t(i)]);
    }
    radios_->setToolButtonStyle(on || !desktop() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    if (desktop()) setFixedWidth(on ? kNarrow : kWide);
    if (rail) fitRail();
    else
        for (QToolButton *b : buttons_) b->setFixedHeight(kButtonHeight);
    analyseTitle_->setVisible(!on && desktop());
    receiveTitle_->setVisible(!on && desktop() && !button(Section::Video)->isHidden());  // su grupo es solo Video
    setAdapterOpen(adapterOpen_);
    updateTips();
    updateIcons();
}

// en horizontal: tan ancha como el nombre mas ancho, y los botones tan altos como el mas alto (icono y dos lineas)
void NavBar::fitRail() {
    QSize most;
    for (QToolButton *b : buttons_) most = most.expandedTo(b->sizeHint());
    for (QToolButton *b : buttons_) b->setFixedHeight(most.height());
    const QMargins m = layout_->contentsMargins();
    setFixedWidth(most.width() + m.left() + m.right());
}

// el nombre partido por el espacio mas cerca de la mitad ("5.8 GHz" / "channels"); sin espacios, entero
QString NavBar::twoLines(QString name) {
    int best = -1;
    for (int i = 0; i < name.size(); i++)
        if (name[i] == QLatin1Char(' ') && (best < 0 || std::abs(i - name.size() / 2) < std::abs(best - name.size() / 2)))
            best = i;
    if (best >= 0) name[best] = QLatin1Char('\n');
    return name;
}

void NavBar::retranslate() {
    receiveTitle_->setText(tr("Receive"));
    analyseTitle_->setText(tr("Analyze"));
    names_[size_t(Section::Video)] = tr("Video");
    names_[size_t(Section::Channels)] = tr("5.8 GHz channels");
    names_[size_t(Section::Elrs)] = tr("ELRS 2.4 GHz");
    shortNames_[size_t(Section::Video)] = names_[size_t(Section::Video)];
    shortNames_[size_t(Section::Channels)] = tr("5.8 GHz");
    shortNames_[size_t(Section::Elrs)] = QStringLiteral("ELRS");
    setCollapsed(collapsed_);  // los nombres, en una linea o en dos, y el ancho
}

// la ayuda de cada boton (plegada, es donde se lee el nombre) y la del enchufe
void NavBar::updateTips() {
    toggle_->setToolTip(collapsed_ ? tr("Expand the sidebar") : tr("Collapse the sidebar"));
    toggle_->setAccessibleName(toggle_->toolTip());
    for (int i = 0; i < kSections; i++) {
        QToolButton *b = buttons_[size_t(i)];
        const QString &name = names_[size_t(i)];
        b->setToolTip(measuring_ == Section(i) ? tr("%1 (measuring)").arg(name) : name);
        b->setAccessibleName(b->toolTip());
        b->setToolTip(QStringLiteral("%1   %2").arg(b->toolTip(), keys_[size_t(i)]));
    }
    radios_->setText(tr("Receivers"));
    radios_->setToolTip(tr("Connect or disconnect each receiver"));
    radios_->setAccessibleName(radios_->text());
}

// los iconos, del color del texto de su boton (src/icons.h): se rehacen al cambiar de seccion o de tema
void NavBar::updateIcons() {
    const QPalette pal = palette();
    // el de plegar no es una seccion: recuadro, color de enlace (se lee tambien en oscuro) y flechas
    toggle_->setIcon(icons::make(collapsed_ ? icons::Kind::Expand : icons::Kind::Collapse,
                                 pal.color(QPalette::Link)));
    for (int i = 0; i < kSections; i++) {
        QToolButton *b = buttons_[size_t(i)];
        const QColor c = pal.color(b->isChecked() ? QPalette::HighlightedText : QPalette::ButtonText);
        const QIcon icon = icons::make(kIcons[i], c);
        b->setIcon(measuring_ == Section(i) ? icons::withDot(icon, goodColour()) : icon);
    }
    radios_->setIcon(icons::make(icons::Kind::Plug, goodColour()));  // verde: conectado
}

void NavBar::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    if (e->type() == QEvent::PaletteChange && radios_) updateIcons();  // cambio de tema
    QWidget::changeEvent(e);
}

// una raya la separa de la pagina, y otra el boton de plegar de las secciones
void NavBar::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setPen(palette().color(QPalette::Mid));
    if (shape_ == ScreenShape::Portrait) return p.drawLine(0, 0, width(), 0);  // abajo: la pagina, encima
    p.drawLine(width() - 1, 0, width() - 1, height());
    if (!desktop()) return;  // sin el boton de plegar
    const int y = toggle_->geometry().bottom() + kToggleGap;
    p.drawLine(toggle_->x(), y, width() - 1 - toggle_->x(), y);
}
