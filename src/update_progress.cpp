#include "update_progress.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QLabel>
#include <QProgressBar>
#include <QScreen>
#include <QVBoxLayout>

#include "app_name.h"

UpdateProgress::UpdateProgress(const QString &version)
    // sin boton de cerrar: a mitad de instalar no se puede cancelar
    : QWidget(nullptr, Qt::Window | Qt::CustomizeWindowHint | Qt::WindowTitleHint) {
    setWindowTitle(QString::fromLatin1(kAppName));
    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(24, 20, 24, 20);
    col->setSpacing(10);
    auto *title = new QLabel(tr("Updating %1 to version %2").arg(QString::fromLatin1(kAppName), version));
    title->setObjectName(QStringLiteral("updateTitle"));
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.2);
    title->setFont(f);
    col->addWidget(title);
    step_ = new QLabel(tr("Installing the new version..."));
    step_->setObjectName(QStringLiteral("updateStep"));
    col->addWidget(step_);
    bar_ = new QProgressBar;
    bar_->setObjectName(QStringLiteral("updateBar"));
    bar_->setRange(0, 1);
    bar_->setValue(0);
    bar_->setTextVisible(false);
    col->addWidget(bar_);
    setFixedSize(sizeHint().expandedTo(QSize(420, 0)));
    // en el centro: la de la version nueva sale donde estaba la de la vieja
    if (const QScreen *s = QGuiApplication::primaryScreen()) move(s->availableGeometry().center() - rect().center());
}

void UpdateProgress::setInstalled(int files, int total) {
    bar_->setRange(0, total);
    bar_->setValue(files);
    bar_->repaint();
}

void UpdateProgress::setOpening() {
    step_->setText(tr("Opening the new version..."));
    bar_->setValue(bar_->maximum());
    repaint();
}

void UpdateProgress::showNow() {
    show();
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}
