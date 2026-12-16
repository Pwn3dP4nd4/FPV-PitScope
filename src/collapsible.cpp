#include "collapsible.h"
#include "app_settings.h"

#include <QHBoxLayout>
#include <QToolButton>
#include <QVBoxLayout>

Collapsible::Collapsible(QWidget *body, const QString &name, const QString &settingsKey, Initial initial)
    : toggle_(new QToolButton), header_(new QHBoxLayout), body_(body), key_(settingsKey) {
    body_->setObjectName(name);
    toggle_->setObjectName(name + QStringLiteral("Toggle"));
    toggle_->setAutoRaise(true);
    toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    // el titulo no impone su ancho: en una pantalla estrecha (movil) se recorta el final
    toggle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    header_->setContentsMargins(0, 0, 0, 0);
    header_->addWidget(toggle_, 1, Qt::AlignLeft);
    v->addLayout(header_);
    v->addWidget(body_);
    setOpen(appSettings().value(key_, initial == Initial::Open).toBool());
    // no checkable: con autoRaise, un boton marcado se ve hundido
    connect(toggle_, &QToolButton::clicked, this, [this] {
        appSettings().setValue(key_, !open_);
        setOpen(!open_);
    });
}

void Collapsible::setTitle(const QString &title, const QString &toolTip) {
    toggle_->setText(title);
    toggle_->setToolTip(toolTip);
}

void Collapsible::addToHeader(QWidget *w) { header_->addWidget(w); }

void Collapsible::setOpen(bool open) {
    open_ = open;
    toggle_->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    body_->setVisible(open || !foldable_);
}

void Collapsible::setFoldable(bool on) {
    foldable_ = on;
    toggle_->setVisible(on);
    setOpen(open_);
}
