#include "update_banner.h"

#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

#include "app_name.h"

namespace {
QUrl releasePage() { return QUrl(QString::fromLatin1(kRepoUrl) + QStringLiteral("/releases/latest")); }
}  // namespace

UpdateBanner::UpdateBanner(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("updateBanner"));
    setAttribute(Qt::WA_StyledBackground);  // un QWidget no pinta el fondo de su hoja de estilo sin esto
    setStyleSheet(QStringLiteral("#updateBanner { background: #2c3e5c; }"
                                 "QLabel { color: white; }"
                                 "QPushButton { color: white; background: transparent; border: 0; border-radius: 4px;"
                                 " padding: 4px 12px; }"
                                 "QPushButton:hover, QPushButton:focus { background: rgba(255, 255, 255, 40); }"
                                 "#updateNow { background: #3d7be0; font-weight: bold; }"
                                 "#updateNow:hover, #updateNow:focus { background: #5a91ea; }"));
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(12, 6, 12, 6);
    text_ = new QLabel;
    text_->setObjectName(QStringLiteral("updateText"));
    text_->setWordWrap(true);
    row->addWidget(text_, 1);
    const auto button = [row](const char *name) {
        auto *b = new QPushButton;
        b->setObjectName(QString::fromLatin1(name));
        row->addWidget(b);
        return b;
    };
    notesBtn_ = button("updateNotes");
    now_ = button("updateNow");
    later_ = button("updateLater");
    connect(notesBtn_, &QPushButton::clicked, this, &UpdateBanner::showNotes);
    connect(now_, &QPushButton::clicked, this, &UpdateBanner::act);
    connect(later_, &QPushButton::clicked, this, [this] {
        dismissed_ = true;
        refresh();
    });
    retranslate();
    refresh();
}

void UpdateBanner::offer(const QString &version, const QString &notes, bool installable) {
    version_ = version;
    notes_ = notes;
    installable_ = installable;
    dismissed_ = false;  // otra version (o la misma, ya descargada): se avisa de nuevo
    if (notesDlg_) notesDlg_->close();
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

void UpdateBanner::refresh() {
    setVisible(!version_.isEmpty() && !dismissed_ && !racing_ && !fullScreen_);
    notesBtn_->setVisible(!notes_.isEmpty());
}

void UpdateBanner::act() {
    dismissed_ = true;
    refresh();
    if (installable_) emit updateRequested();
    else QDesktopServices::openUrl(releasePage());
}

// En una ventana aparte, no modal: se puede seguir usando la app mientras se leen
void UpdateBanner::showNotes() {
    if (!notesDlg_) {
        auto *dlg = new QDialog(window());
        dlg->setObjectName(QStringLiteral("updateNotesDialog"));
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->resize(640, 480);
        auto *col = new QVBoxLayout(dlg);
        auto *browser = new QTextBrowser;
        browser->setOpenExternalLinks(true);  // los enlaces de la release, en el navegador
        col->addWidget(browser);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::close);
        col->addWidget(buttons);
        notesDlg_ = dlg;
    }
    notesDlg_->setWindowTitle(tr("What's new in %1 %2").arg(QString::fromLatin1(kAppName), version_));
    notesDlg_->findChild<QTextBrowser *>()->setMarkdown(notes_);
    notesDlg_->show();
    notesDlg_->raise();
}

void UpdateBanner::retranslate() {
    text_->setText(tr("A new version of %1 is available: %2.").arg(QString::fromLatin1(kAppName), version_));
    notesBtn_->setText(tr("What's new"));
    now_->setText(installable_ ? tr("Update") : tr("Download"));
    later_->setText(tr("Later"));
}

void UpdateBanner::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    QWidget::changeEvent(e);
}
