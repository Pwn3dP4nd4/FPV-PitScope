// MainWindow: capturas, video en MP4 y grabaciones IQ
#include "main_window.h"
#include "analyzer_style.h"
#include "app_name.h"
#include "app_settings.h"
#include "video_recorder.h"
#include "video_widget.h"
#ifdef Q_OS_WASM
#include "web_save.h"
#endif

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStorageInfo>
#include <QTimer>

QString MainWindow::recordingsDir() const {
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + kAppName;
}

QString MainWindow::snapshotsDir() const {
    const QString def = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QLatin1Char('/') + kAppName;
    return appSettings().value("snapshotDir", def).toString();
}

QString MainWindow::videosDir() const {
    const QString def = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + QLatin1Char('/') + kAppName;
    return appSettings().value("videoDir", def).toString();
}

void MainWindow::chooseMediaDir(const char *key, bool videos) {
    const QString cur = videos ? videosDir() : snapshotsDir();
    QDir().mkpath(cur);
    const QString d = QFileDialog::getExistingDirectory(
        this, videos ? tr("Folder for the videos") : tr("Folder for the snapshots"), cur);
    if (d.isEmpty()) return;
    appSettings().setValue(key, d);
    statusBar()->showMessage((videos ? tr("Videos will be saved in %1") : tr("Snapshots will be saved in %1"))
                                 .arg(QDir::toNativeSeparators(d)), 8000);
    updateMediaButtons();  // carpeta en los tooltips
}

QString MainWindow::mediaFileName(const QString &dir, const QString &ext) const {
    QString base = dir + QStringLiteral("/fpv-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    if (const QString ch = channelTag(watching_); !ch.isEmpty()) base += QLatin1Char('-') + ch;
    QString f = base + ext;
    for (int i = 2; QFileInfo::exists(f); ++i) f = QStringLiteral("%1-%2%3").arg(base).arg(i).arg(ext);
    return f;
}

void MainWindow::takeSnapshot() {
    const QImage img = video_->hasLiveFrame() ? video_->snapshot() : QImage();
    if (img.isNull()) {
        statusBar()->showMessage(tr("No picture to capture"), 4000);
        return;
    }
    const QString dir = snapshotsDir();
#ifdef Q_OS_WASM
    // en el navegador no hay carpeta: se descarga (en Android, se comparte). Dentro del clic, o no deja compartir
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    webSave(png, QFileInfo(mediaFileName(dir, QStringLiteral(".png"))).fileName(), "image/png");
    return;
#endif
    if (!QDir().mkpath(dir)) {
        QMessageBox::warning(this, kAppName, tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const QString path = mediaFileName(dir, QStringLiteral(".png"));
    if (QFile reserve(path); !reserve.open(QIODevice::WriteOnly)) {  // reservar el nombre (dos capturas en el mismo segundo)
        statusBar()->showMessage(tr("Could not save the snapshot to %1").arg(QDir::toNativeSeparators(path)), 10000);
        return;
    }
    // Comprimir el PNG lleva unas decenas de ms: fuera del hilo de la GUI para no saltarse fotogramas al pintar
    snapPool_.start([this, img, path] {
        const bool ok = img.save(path, "PNG");
        QMetaObject::invokeMethod(this, [this, ok, path] {
            if (ok) {
                statusBar()->showMessage(tr("Snapshot saved: %1").arg(QDir::toNativeSeparators(path)), 8000);
            } else {
                QFile::remove(path);
                statusBar()->showMessage(tr("Could not save the snapshot to %1").arg(QDir::toNativeSeparators(path)), 10000);
            }
        }, Qt::QueuedConnection);
    });
}

void MainWindow::toggleVideoRecording() {
    if (dvr_->isRecording()) {
        videoBackend()->setFrameTap({});
        dvr_->stop();  // termina el archivo en su hilo; luego onVideoRecorded()
        statusBar()->showMessage(tr("Finishing the video..."));
        return;
    }
    if (!dvrBtn_->isEnabled()) return;  // sin canal o sin codificador
    const QString dir = videosDir();
    if (!QDir().mkpath(dir)) {
        QMessageBox::warning(this, kAppName, tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const qint64 avail = QStorageInfo(dir).bytesAvailable();
    if (avail >= 0 && avail < 500LL * 1000 * 1000) {
        QMessageBox::warning(this, kAppName, tr("Only %1 MB free in %2: the video takes about 60 MB per minute.")
                                                 .arg(avail / 1000000).arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const auto asp = video_->aspect();
    const double aspect = asp == VideoWidget::Aspect::R16x9 ? 16.0 / 9 : asp == VideoWidget::Aspect::R4x3 ? 4.0 / 3 : 0;
    const QString path = mediaFileName(dir, QStringLiteral(".mp4"));
    if (!dvr_->start(path, aspect, lastStatus_.rate)) return;
    VideoRecorder *rec = dvr_;
    videoBackend()->setFrameTap([rec](const QImage &img, qint64 ns) { rec->push(img, ns); });
    statusBar()->showMessage(tr("Recording video to %1").arg(QDir::toNativeSeparators(path)), 8000);
    dvrTick_->start();
    dvrSpace_->start();
    updateMediaButtons();
}

void MainWindow::checkVideoSpace() {
    if (!dvr_->isRecording()) return;
    const qint64 avail = QStorageInfo(QFileInfo(dvr_->path()).absolutePath()).bytesAvailable();
    if (avail < 0 || avail >= 100LL * 1000 * 1000) return;
    toggleVideoRecording();  // parar: el MP4 queda bien cerrado
    QMessageBox::warning(this, kAppName, tr("The disk is almost full (%1 MB free): the video recording was stopped.\n\n%2")
                                             .arg(avail / 1000000).arg(QDir::toNativeSeparators(dvr_->path())));
}

void MainWindow::onVideoRecorded(const QString &path, bool ok, bool noPicture, const QString &error, int frames,
                                 int dropped, double seconds) {
    // Puede terminar por si solo (error al codificar o escribir): dejar de enviarle fotogramas
    videoBackend()->setFrameTap({});
    dvrTick_->stop();
    dvrSpace_->stop();
    updateMediaButtons();
    const QString file = QDir::toNativeSeparators(path);
    if (ok) {
        QString m = tr("Video saved: %1 (%2 s, %3 MB)")
                        .arg(file)
                        .arg(seconds, 0, 'f', 1)
                        .arg(QFileInfo(path).size() / 1e6, 0, 'f', 1);
        if (dropped > 0) m += QStringLiteral("  ") + tr("%n frame(s) lost: the encoder could not keep up", nullptr, dropped);
        statusBar()->showMessage(m, 15000);
    } else if (noPicture) {
        statusBar()->showMessage(tr("No video recorded: no picture was received"), 10000);
    } else if (frames > 0) {
        QMessageBox::warning(this, kAppName, tr("The video recording stopped because of an error:\n%1\n\n"
                                                "What was recorded until then was saved in %2")
                                                 .arg(error, file));
    } else {
        QMessageBox::warning(this, kAppName, tr("The video recording failed:\n%1\n\n%2").arg(error, file));
    }
}

void MainWindow::updateMediaButtons() {
    const bool watchingNow = open_ && lastStatus_.open && lastStatus_.mode == RadioMode::Watch;
    snapBtn_->setText(tr("Snapshot"));
    snapBtn_->setEnabled(watchingNow);
#ifdef Q_OS_WASM
    snapBtn_->setToolTip(tr("Save the current picture as PNG (S)"));
#else
    snapBtn_->setToolTip(tr("Save the current picture as PNG (S). Folder: %1").arg(QDir::toNativeSeparators(snapshotsDir())));
#endif
    const bool rec = dvr_->isRecording();
    if (rec) {
        const qint64 s = dvr_->elapsedMs() / 1000;
        const QString t = QStringLiteral("%1:%2").arg(s / 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
        dvrBtn_->setText(t);
        static const QString red =
            QStringLiteral("QPushButton{color:white;background:%1;font-weight:bold;}").arg(kAlertColour.name());
        if (dvrBtn_->styleSheet() != red) {  // cada 250 ms: no repolir si no cambia
            dvrBtn_->setStyleSheet(red);
            dvrBtn_->setIcon(dvrIcon());
        }
        dvrBtn_->setToolTip(tr("Recording to %1. Press again (R) to stop.").arg(QDir::toNativeSeparators(dvr_->path())));
        video_->setRecIndicator(QStringLiteral("REC ") + t);
        dvrAct_->setText(tr("Stop recording the &video") + QStringLiteral("\tR"));
    } else {
        dvrBtn_->setText(tr("Record video"));
        if (!dvrBtn_->styleSheet().isEmpty()) {
            dvrBtn_->setStyleSheet(QString());
            dvrBtn_->setIcon(dvrIcon());
        }
        dvrBtn_->setToolTip(VideoRecorder::available()
                                ? tr("Record the picture to an MP4 file (R); press again to stop. Folder: %1")
                                      .arg(QDir::toNativeSeparators(videosDir()))
                                : tr("Cannot record video: install the ffmpeg program (Linux) or Microsoft's Media Feature Pack "
                                     "(Windows N editions)."));
        video_->setRecIndicator(QString());
        dvrAct_->setText(tr("Start recording the &video") + QStringLiteral("\tR"));
    }
    // Para empezar hace falta estar viendo un canal; mientras graba siempre se puede parar
    dvrBtn_->setEnabled(rec || (watchingNow && VideoRecorder::available()));
    snapAct_->setEnabled(snapBtn_->isEnabled());
    dvrAct_->setEnabled(dvrBtn_->isEnabled());
}

void MainWindow::updateRecordButton() {
    // kepyur solo graba la senal que se esta viendo: sin canal sintonizado no haria nada
    const bool watchingNow = open_ && lastStatus_.open && lastStatus_.mode == RadioMode::Watch && lastStatus_.msps > 0;
    recBtn_->setEnabled(watchingNow && recPrefix_.isEmpty());
    if (!recPrefix_.isEmpty()) {
        recBtn_->setText(tr("Recording..."));
    } else {
        recBtn_->setText(tr("Record IQ 5 s"));
        const double msps = lastStatus_.msps > 0 ? lastStatus_.msps : 20;
        QString tip = tr("Saves 5 s of the raw signal of the channel being watched (about %1 MB at %2 MS/s), "
                         "for analysis or replay with kepyur's kp_replay. A .sigmf-meta file next to it opens it "
                         "in inspectrum, GNU Radio or Universal Radio Hacker.")
                          .arg(qRound(msps * 1e6 * 4 * kRecSeconds / 1e6))
                          .arg(msps, 0, 'f', 0);
        if (digitalWatch_ && lastStatus_.msps > 0 && lastStatus_.msps < 40)
            tip += QStringLiteral("\n\n") + tr("At %1 MS/s only about %2 MHz of this %3 MHz wide signal fit: choose "
                                               "40 MS/s to record all of it.")
                                                .arg(lastStatus_.msps, 0, 'f', 0)
                                                .arg(lastStatus_.msps * 0.9, 0, 'f', 0)
                                                .arg(digitalPilot_.bwMHz, 0, 'f', 0);
        recBtn_->setToolTip(tip);
    }
}

void MainWindow::startRecording() {
    if (lastStatus_.msps <= 0 || !recPrefix_.isEmpty()) return;
    const QString dir = recordingsDir();
    QDir().mkpath(dir);
    // complejos int16: 4 bytes por muestra (kepyur Radio::record_bank)
    const qint64 bytes = qint64(lastStatus_.msps * 1e6) * 4 * kRecSeconds;
    const qint64 avail = QStorageInfo(dir).bytesAvailable();
    if (avail >= 0 && avail < bytes + bytes / 5) {
        QMessageBox::warning(this, kAppName,
                             tr("Not enough free space in %1: the recording needs about %2 MB and there are %3 MB free.")
                                 .arg(QDir::toNativeSeparators(dir)).arg(bytes / 1000000).arg(avail / 1000000));
        return;
    }
    recStartedAt_ = QDateTime::currentDateTimeUtc();
    // nombre con el canal: rec-AAAAMMDD-HHMMSS-R4[-hdzero]
    recPilot_ = digitalWatch_ ? digitalPilot_ : Pilot{};
    if (!digitalWatch_) {
        recPilot_.freqMHz = lastStatus_.watchMHz;
        recPilot_.name = channelTag(lastStatus_.watchMHz);
    }
    QString tag = recPilot_.name.isEmpty() ? QStringLiteral("%1").arg(recPilot_.freqMHz, 0, 'f', 0) : recPilot_.name;
    if (recPilot_.isDigital()) tag += QLatin1Char('-') + recPilot_.digital;
    recPrefix_ = dir + "/rec-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + QLatin1Char('-') + tag;
    recStarted_.start();
    emit requestRecord(kRecSeconds, recPrefix_);
    QString msg = tr("Recording %1 s (about %2 MB) to %3.cs16...")
                      .arg(kRecSeconds).arg(bytes / 1000000).arg(QDir::toNativeSeparators(recPrefix_));
    if (digitalWatch_ && lastStatus_.msps < 40)  // p.ej. Windows, que ve a 20 MS/s por defecto
        msg += QStringLiteral("  ") + tr("WARNING: at %1 MS/s only part of this %2 MHz wide signal is recorded.")
                                          .arg(lastStatus_.msps, 0, 'f', 0)
                                          .arg(digitalPilot_.bwMHz, 0, 'f', 0);
    statusBar()->showMessage(msg);
    recCheck_->start();
    updateRecordButton();
}

void MainWindow::checkRecording() {
    // kepyur escribe el .json al cerrar la grabacion: es la senal de que ha terminado bien
    const QFileInfo cs(recPrefix_ + ".cs16"), js(recPrefix_ + ".json");
    const bool done = js.exists();
    const bool timedOut = recStarted_.elapsed() > (kRecSeconds + 20) * 1000;
    if (!done && !timedOut) return;
    recCheck_->stop();
    if (done) {
        QFile jf(js.absoluteFilePath());
        QJsonObject rec;
        if (jf.open(QIODevice::ReadOnly)) rec = QJsonDocument::fromJson(jf.readAll()).object();
        writeSigmfMeta(rec);
        // huecos del flujo (cmake/kepyur_patches.cmake, conjunto "iqrec"): muestras perdidas dentro del fichero
        const int gaps = rec.value("gaps").toInt();
        QString msg = tr("Recorded: %1 (%2 MB)").arg(QDir::toNativeSeparators(cs.absoluteFilePath())).arg(cs.size() / 1000000);
        if (gaps > 0) msg += QStringLiteral("  ") + tr("WARNING: %n gap(s) in the stream, listed in the .json", "", gaps);
        statusBar()->showMessage(msg, 20000);
    } else {
        const QString why = cs.exists() ? tr("incomplete, the channel was left while recording")
                                        : tr("the file could not be created, see the log (File > Open log folder)");
        statusBar()->showMessage(tr("Recording failed: %1").arg(why), 15000);
    }
    recPrefix_.clear();
    updateRecordButton();
}

void MainWindow::writeSigmfMeta(const QJsonObject &rec) {
    // SigMF (https://sigmf.org): el .cs16 tal cual (core:dataset, "non-conforming dataset"), int16 I/Q little
    // endian con el valor de 12 bits del chip desplazado 4 bits. Cada hueco del flujo abre un capture nuevo, que es
    // como SigMF marca una discontinuidad.
    const double fs = rec.value("sample_rate").toDouble();
    if (fs <= 0) return;
    const double centre = rec.value("centre_hz").toDouble();
    const double samples = rec.value("samples").toDouble();
    QJsonObject global{
        {"core:datatype", "ci16_le"},
        {"core:sample_rate", fs},
        {"core:version", "1.0.0"},
        {"core:dataset", QFileInfo(recPrefix_ + ".cs16").fileName()},
        {"core:recorder", QStringLiteral("%1 %2").arg(kAppName, KP_VERSION)},
        {"core:hw", "RTL8812BU (RTL8822B baseband logic-analyser tap via wifi-sdr), 12-bit samples << 4"},
        {"core:description", QStringLiteral("Watched %1 MHz (%2)").arg(recPilot_.freqMHz, 0, 'f', 1)
                                 .arg(recPilot_.isDigital() ? recPilot_.digital : QStringLiteral("analog"))},
    };
    QJsonArray captures;
    captures.append(QJsonObject{{"core:sample_start", 0},
                                {"core:frequency", centre},
                                {"core:datetime", recStartedAt_.toString(Qt::ISODateWithMs)}});
    for (const auto &g : rec.value("gap_at").toArray())
        captures.append(QJsonObject{{"core:sample_start", g.toDouble()}, {"core:frequency", centre}});
    QJsonArray annotations;
    if (recPilot_.isDigital()) {
        annotations.append(QJsonObject{
            {"core:sample_start", 0},
            {"core:sample_count", samples},
            {"core:freq_lower_edge", (recPilot_.freqMHz - recPilot_.bwMHz / 2) * 1e6},
            {"core:freq_upper_edge", (recPilot_.freqMHz + recPilot_.bwMHz / 2) * 1e6},
            {"core:label", recPilot_.digital},
            {"core:comment", QStringLiteral("found by the scan: %1 MHz wide, %2 dB over the noise floor")
                                 .arg(recPilot_.bwMHz, 0, 'f', 1).arg(recPilot_.snrDb, 0, 'f', 1)},
        });
    }
    const QJsonObject meta{{"global", global}, {"captures", captures}, {"annotations", annotations}};
    QFile f(recPrefix_ + ".sigmf-meta");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QJsonDocument(meta).toJson(QJsonDocument::Indented));
}
