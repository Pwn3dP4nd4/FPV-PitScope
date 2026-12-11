#include "serial_link_qt.h"

#include <QMutex>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QTimer>

namespace {
// Los puertos que tiene abiertos algun QtSerialLink, de todos los hilos (cada C5Backend va en el suyo)
QMutex takenMutex;
QStringList taken;
}  // namespace

void QtSerialLink::open() {
    if (!port_) {
        port_ = new QSerialPort(this);
        connect(port_, &QSerialPort::readyRead, this, &SerialLink::readyRead);
        connect(port_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError e) {
            if (e == QSerialPort::ResourceError) emit lost();  // desenchufado
        });
    }
    QStringList ports;
    for (const auto &p : QSerialPortInfo::availablePorts())
        if (p.hasVendorIdentifier() && p.vendorIdentifier() == kEspressifVid) ports << p.portName();
    release();  // la de antes, si se abre otra vez sin cerrar
    {
        QMutexLocker lock(&takenMutex);
        claimed_ = freeBoard(ports, taken);
        if (!claimed_.isEmpty()) taken << claimed_;
    }
    if (claimed_.isEmpty()) {
        emit openFinished(Open::NotFound);
        return;
    }
    port_->setPortName(claimed_);
    const bool ok = port_->open(QIODevice::ReadWrite);
    if (!ok) release();
    emit openFinished(ok ? Open::Ok : Open::Failed);
}

void QtSerialLink::close() {
    if (isOpen()) {
        port_->waitForBytesWritten(200);
        port_->close();
    }
    release();
}

void QtSerialLink::release() {
    QMutexLocker lock(&takenMutex);
    taken.removeAll(claimed_);
    claimed_.clear();
}

bool QtSerialLink::isOpen() const { return port_ && port_->isOpen(); }
QString QtSerialLink::portName() const { return port_ ? port_->portName() : QString(); }
QString QtSerialLink::errorString() const { return port_ ? port_->errorString() : QString(); }
void QtSerialLink::write(const QByteArray &data) { port_->write(data); }
QByteArray QtSerialLink::readAll() { return port_->readAll(); }
// DTR bajo antes de soltar RTS: el C5 arranca su programa (con DTR alto se quedaria esperando firmware). Desde la
// apertura (los dos altos), bajar DTR ya lo reinicia; RTS alto 100 ms y suelto, como el instalador de ESPsoup
void QtSerialLink::resetBoard() {
    if (!isOpen()) return;
    port_->setDataTerminalReady(false);
    port_->setRequestToSend(true);
    QTimer::singleShot(100, port_, [p = port_] { p->setRequestToSend(false); });
}
