#include "serial_link_qt.h"

#include <QSerialPort>
#include <QSerialPortInfo>

SerialLink::Open QtSerialLink::open() {
    if (!port_) {
        port_ = new QSerialPort(this);
        connect(port_, &QSerialPort::readyRead, this, &SerialLink::readyRead);
        connect(port_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError e) {
            if (e == QSerialPort::ResourceError) emit lost();  // desenchufado
        });
    }
    QSerialPortInfo found;
    for (const auto &p : QSerialPortInfo::availablePorts())
        if (p.hasVendorIdentifier() && p.vendorIdentifier() == kEspressifVid) found = p;
    if (found.isNull()) return Open::NotFound;
    port_->setPort(found);
    return port_->open(QIODevice::ReadWrite) ? Open::Ok : Open::Failed;
}

void QtSerialLink::close() {
    if (!isOpen()) return;
    port_->waitForBytesWritten(200);
    port_->close();
}

bool QtSerialLink::isOpen() const { return port_ && port_->isOpen(); }
QString QtSerialLink::portName() const { return port_ ? port_->portName() : QString(); }
QString QtSerialLink::errorString() const { return port_ ? port_->errorString() : QString(); }
void QtSerialLink::write(const QByteArray &data) { port_->write(data); }
QByteArray QtSerialLink::readAll() { return port_->readAll(); }
bool QtSerialLink::waitForReadyRead(int ms) { return port_->waitForReadyRead(ms); }
