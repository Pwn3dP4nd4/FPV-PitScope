#include "action_button.h"
#include "icons.h"

#include <QApplication>
#include <QEvent>

#include <algorithm>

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
}  // namespace

ActionButton::ActionButton(Action action, QWidget *parent) : QPushButton(parent), action_(action) {
    setIconSize(QSize(kButtonIcon, kButtonIcon));
    setFixedHeight(kButtonHeight);
    setAction(action);
}

void ActionButton::setAction(Action action) {
    action_ = action;
    const QString outlined = QString::fromLatin1(kOutlined).arg(kButtonRadius);
    const QString sheet = action == Action::Start ? outlined + QString::fromLatin1(kFilled) : outlined;
    if (styleSheet() != sheet) setStyleSheet(sheet);  // no repolir si no cambia
    updateIcon();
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
    const QPalette::ColorRole role = !isEnabled() ? QPalette::PlaceholderText
                                     : start      ? QPalette::HighlightedText
                                                  : QPalette::ButtonText;
    // de la aplicacion: la del boton la cambia su hoja de estilo (apagado, el icono seguia blanco)
    const QColor colour = QApplication::palette().color(QPalette::Active, role);
    QIcon icon = icons::make(start ? icons::Kind::Play : icons::Kind::Stop, colour);
    // apagado, el color ya es el suyo: sin esto Qt lo vuelve a aclarar
    icon.addPixmap(icon.pixmap(iconSize()), QIcon::Disabled);
    setIcon(icon);
}

void ActionButton::changeEvent(QEvent *e) {
    QPushButton::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::EnabledChange) updateIcon();
}
