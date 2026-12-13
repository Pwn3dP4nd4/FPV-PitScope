#include "action_button.h"
#include "icons.h"

#include <QApplication>
#include <QEvent>
#include <QMenu>
#include <QShortcut>

#include <algorithm>

QString pressWith(QAbstractButton *b, const QKeySequence &key) {
    // WindowShortcut con el boton de padre: Qt no la activa si el boton esta escondido o apagado
    auto *s = new QShortcut(key, b);
    QObject::connect(s, &QShortcut::activated, b, &QAbstractButton::click);
    return key.toString(QKeySequence::NativeText);
}

namespace {
// con la paleta, como la de la barra (src/nav_bar.cpp): vale con los tres temas
const char kOutlined[] = R"(
QPushButton { background: palette(button); color: palette(button-text); border: 1px solid palette(mid);
              border-radius: %1px; padding: 0 14px; }
QPushButton:hover, QPushButton:focus { border-color: palette(highlight); }
QPushButton:pressed { background: palette(midlight); }
QPushButton:disabled { background: transparent; color: palette(placeholder-text); }
)";
const char kFilled[] = R"(
QPushButton:enabled { background: palette(highlight); color: palette(highlighted-text);
                      border-color: palette(highlight); }
QPushButton:enabled:hover, QPushButton:enabled:focus { border-color: palette(highlighted-text); }
)";
// las esquinas del lado por donde se pegan el boton y su desplegable, rectas
const char kJoinRight[] = "QPushButton { border-top-right-radius: 0; border-bottom-right-radius: 0; }";
const char kJoinLeft[] = R"(
QToolButton { border-top-left-radius: 0; border-bottom-left-radius: 0; padding: 0; }
QToolButton::menu-indicator { image: none; width: 0; }
)";

// la hoja de un boton (QPushButton) o de su desplegable (QToolButton): empezar, relleno; parar o apagado, con borde
QString sheetFor(const char *cls, bool filled) {
    QString sheet = QString::fromLatin1(kOutlined).arg(kButtonRadius);
    if (filled) sheet += QString::fromLatin1(kFilled);
    return sheet.replace(QLatin1String("QPushButton"), QLatin1String(cls));
}

// el color del icono, como el del texto
QColor iconColour(bool enabled, bool filled) {
    const QPalette::ColorRole role = !enabled ? QPalette::PlaceholderText
                                     : filled ? QPalette::HighlightedText
                                              : QPalette::ButtonText;
    // de la aplicacion: la del boton la cambia su hoja de estilo (apagado, el icono seguia blanco)
    return QApplication::palette().color(QPalette::Active, role);
}

QIcon iconFor(icons::Kind kind, const QColor &colour, const QSize &size) {
    QIcon icon = icons::make(kind, colour);
    // apagado, el color ya es el suyo: sin esto Qt lo vuelve a aclarar
    icon.addPixmap(icon.pixmap(size), QIcon::Disabled);
    return icon;
}
}  // namespace

ActionButton::ActionButton(Action action, Size size, QWidget *parent) : QPushButton(parent), action_(action) {
    const bool slim = size == Size::Slim;
    setIconSize(QSize(slim ? kSlimButtonIcon : kButtonIcon, slim ? kSlimButtonIcon : kButtonIcon));
    setFixedHeight(slim ? kSlimButtonHeight : kButtonHeight);
    setAction(action);
}

void ActionButton::setAction(Action action) {
    const bool changed = action != action_;
    action_ = action;
    QString sheet = sheetFor("QPushButton", action == Action::Start);
    if (joined_) sheet += QString::fromLatin1(kJoinRight);
    if (styleSheet() != sheet) setStyleSheet(sheet);  // no repolir si no cambia
    updateIcon();
    if (changed) emit lookChanged();
}

void ActionButton::setJoinedRight(bool joined) {
    joined_ = joined;
    setAction(action_);
}

void ActionButton::reserveWidthFor(const QStringList &texts) {
    texts_ = texts;
    updateGeometry();
}

// lo que pide el boton con su texto, mas lo que le falte para el mas largo: vale con cualquier idioma, letra y tema
QSize ActionButton::sizeHint() const {
    QSize s = QPushButton::sizeHint();
    const auto width = [this](const QString &t) { return fontMetrics().size(Qt::TextShowMnemonic, t).width(); };
    const int now = width(text());
    int widest = now;
    for (const QString &t : texts_) widest = std::max(widest, width(t));
    s.rwidth() += widest - now;
    return s;
}

void ActionButton::updateIcon() {
    const bool start = action_ == Action::Start;
    setIcon(iconFor(start ? icons::Kind::Play : icons::Kind::Stop, iconColour(isEnabled(), start), iconSize()));
}

void ActionButton::changeEvent(QEvent *e) {
    QPushButton::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::EnabledChange) updateIcon();
    if (e->type() == QEvent::EnabledChange) emit lookChanged();
}

// ---- su desplegable ----------------------------------------------------------------------------------------

ActionMenuButton::ActionMenuButton(ActionButton *main, QMenu *menu, QWidget *parent)
    : QToolButton(parent), main_(main) {
    main->setJoinedRight(true);
    setMenu(menu);
    setPopupMode(QToolButton::InstantPopup);
    setFixedSize(main->maximumHeight() - 4, main->maximumHeight());  // fijo: setFixedHeight en el constructor
    setIconSize(main->iconSize());
    connect(main, &ActionButton::lookChanged, this, &ActionMenuButton::restyle);
    restyle();
}

void ActionMenuButton::restyle() {
    // relleno como el boton mientras este activo y sea de empezar: se ven como uno solo
    const bool filled = main_->isEnabled() && main_->action() == ActionButton::Action::Start && isEnabled();
    const QString sheet = sheetFor("QToolButton", filled) + QString::fromLatin1(kJoinLeft);
    if (styleSheet() != sheet) setStyleSheet(sheet);
    setIcon(iconFor(icons::Kind::Down, iconColour(isEnabled(), filled), iconSize()));
}

void ActionMenuButton::changeEvent(QEvent *e) {
    QToolButton::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::EnabledChange) restyle();
}
