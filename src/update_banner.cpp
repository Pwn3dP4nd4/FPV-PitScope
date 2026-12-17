#include "update_banner.h"

#include <QDesktopServices>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>

#include "app_name.h"

UpdateBanner::UpdateBanner(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("updateBanner"));
    setAttribute(Qt::WA_StyledBackground);  // un QWidget no pinta el fondo de su hoja de estilo sin esto
    setStyleSheet(QStringLiteral("#updateBanner { background: #2c3e5c; }"
                                 "QLabel { color: white; }"
                                 "QPushButton { color: white; background: transparent; border: 0; border-radius: 4px;"
                                 " padding: 4px 12px; }"
                                 "QPushButton:hover, QPushButton:focus { background: rgba(255, 255, 255, 40); }"
                                 "#updateDownload { background: #3d7be0; font-weight: bold; }"
                                 "#updateDownload:hover, #updateDownload:focus { background: #5a91ea; }"));
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(12, 6, 12, 6);
    text_ = new QLabel;
    text_->setObjectName(QStringLiteral("updateText"));
    text_->setWordWrap(true);
    download_ = new QPushButton;
    download_->setObjectName(QStringLiteral("updateDownload"));
    later_ = new QPushButton;
    later_->setObjectName(QStringLiteral("updateLater"));
    row->addWidget(text_, 1);
    row->addWidget(download_);
    row->addWidget(later_);
    connect(download_, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl(QString::fromLatin1(kRepoUrl) + QStringLiteral("/releases/latest")));
        dismissed_ = true;
        refresh();
    });
    connect(later_, &QPushButton::clicked, this, [this] {
        dismissed_ = true;
        refresh();
    });
    retranslate();
    refresh();
}

void UpdateBanner::offer(const QString &version) {
    version_ = version;
    dismissed_ = false;  // otra version: se avisa de nuevo
    retranslate();
    refresh();
}

void UpdateBanner::setRacing(bool on) {
    racing_ = on;
    refresh();
}

void UpdateBanner::setFullScreen(bool on) {
    fullScreen_ = on;
    refresh();
}

void UpdateBanner::refresh() { setVisible(!version_.isEmpty() && !dismissed_ && !racing_ && !fullScreen_); }

void UpdateBanner::retranslate() {
    text_->setText(tr("A new version of %1 is available: %2.").arg(QString::fromLatin1(kAppName), version_));
    download_->setText(tr("Download"));
    later_->setText(tr("Later"));
}

void UpdateBanner::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    QWidget::changeEvent(e);
}
