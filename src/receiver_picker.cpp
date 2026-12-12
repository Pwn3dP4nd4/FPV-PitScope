#include "receiver_picker.h"

#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QStandardItemModel>

#include "app_settings.h"

using receivers::Prefer;
using receivers::Receiver;

ReceiverPicker::ReceiverPicker(receivers::Task task, const char *settingsKey, QWidget *parent)
    : QWidget(parent), task_(task) {
    auto *row = new QHBoxLayout;
    label_ = new QLabel;
    combo_ = new QComboBox;
    combo_->setObjectName(QStringLiteral("receiver"));
    // los nombres de las radios no se traducen
    combo_->addItem(QString(), int(Prefer::Auto));
    combo_->addItem(QStringLiteral("RTL8812BU"), int(Prefer::Rtl8812bu));
    combo_->addItem(QStringLiteral("ESP32-C5"), int(Prefer::Esp32c5));
    auto *model = qobject_cast<QStandardItemModel *>(combo_->model());
    if (!receivers::canDo(Receiver::Esp32c5, task)) model->item(2)->setEnabled(false);
    const int saved = combo_->findData(appSettings().value(settingsKey, int(Prefer::Auto)).toInt());
    combo_->setCurrentIndex(saved >= 0 && model->item(saved)->isEnabled() ? saved : 0);
    measuring_ = new QLabel;
    measuring_->setObjectName(QStringLiteral("measuringWith"));
    measuring_->hide();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->addLayout(row);
    v->addWidget(measuring_);
    row->addWidget(label_);
    row->addWidget(combo_, 1);
    const QString key = QString::fromLatin1(settingsKey);
    connect(combo_, &QComboBox::currentIndexChanged, this, [this, key] {
        appSettings().setValue(key, combo_->currentData().toInt());
        emit changed(prefer());
    });
    retranslate();
}

Prefer ReceiverPicker::prefer() const { return static_cast<Prefer>(combo_->currentData().toInt()); }

void ReceiverPicker::setPrefer(Prefer p) { combo_->setCurrentIndex(combo_->findData(int(p))); }

namespace {
QString nameOf(Receiver r) { return r == Receiver::Esp32c5 ? QStringLiteral("ESP32-C5") : QStringLiteral("RTL8812BU"); }
}  // namespace

void ReceiverPicker::setMeasuring(Receiver r) {
    on_ = r;
    combo_->setEnabled(r == Receiver::None);
    measuring_->setVisible(r != Receiver::None);
    retranslate();
}

void ReceiverPicker::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    QWidget::changeEvent(e);
}

void ReceiverPicker::retranslate() {
    label_->setText(tr("Receiver"));
    combo_->setItemText(0, tr("Auto"));
    QString tip = task_ == receivers::Task::Video
                      ? tr("Which radio shows the video. Auto: the RTL8812BU adapter (colour, full resolution), "
                           "otherwise the ESP32-C5 (black and white, 48 pixels per line).")
                      : tr("Which radio measures. Auto: the RTL8812BU adapter if it is free (it listens longer and "
                           "recognises digital video), otherwise the ESP32-C5. An analysis keeps its radio until it "
                           "stops.");
    if (!receivers::canDo(Receiver::Esp32c5, task_))
        tip += QStringLiteral("\n") + tr("The ESP32-C5 cannot do this analyzer yet: it reads the 2.4 GHz band "
                                         "differently from the adapter.");
    combo_->setToolTip(tip);
    if (on_ != Receiver::None) measuring_->setText(tr("Measuring with the %1").arg(nameOf(on_)));
}
