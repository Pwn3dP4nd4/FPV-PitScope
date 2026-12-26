// La lista de AP de la tarjeta WiFi del equipo en Linux (WifiScanner::system): NetworkManager por D-Bus, la que ya
// tiene de su ultimo escaneo. Leerla no pide permisos; pedir otro escaneo (RequestScan) puede pedirlos (polkit): si
// no se puede, NetworkManager escanea solo cada poco. Sin NetworkManager o sin tarjeta WiFi, no hay nombres.
// Windows: wifi_scanner_win.cpp. Solo la usa la app (src/main.cpp).
#include "wifi_scanner.h"

#include <QDBusArgument>  // qdbus_cast
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QList>
#include <QVariantMap>

namespace {
const QString kNm = QStringLiteral("org.freedesktop.NetworkManager");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
// Se pregunta en el hilo de la GUI: NetworkManager contesta en milisegundos; si tarda mas, esta vez sin nombres
constexpr int kTimeoutMs = 1000;
constexpr uint kDeviceWifi = 2;  // NM_DEVICE_TYPE_WIFI

// Una llamada sin introspeccion (QDBusInterface la haria, y bloquea hasta 25 s si el servicio no contesta)
QDBusMessage call(const QString &path, const QString &iface, const QString &method, const QVariantList &args = {}) {
    QDBusMessage m = QDBusMessage::createMethodCall(kNm, path, iface, method);
    m.setArguments(args);
    return QDBusConnection::systemBus().call(m, QDBus::Block, kTimeoutMs);
}

bool ok(const QDBusMessage &r) { return r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty(); }

QList<QDBusObjectPath> paths(const QDBusMessage &r) {
    return ok(r) ? qdbus_cast<QList<QDBusObjectPath>>(r.arguments().constFirst()) : QList<QDBusObjectPath>{};
}

bool isWifi(const QString &device) {
    const QDBusMessage r =
        call(device, kProps, QStringLiteral("Get"), {kNm + QStringLiteral(".Device"), QStringLiteral("DeviceType")});
    return ok(r) && r.arguments().constFirst().value<QDBusVariant>().variant().toUInt() == kDeviceWifi;
}

// Lo que da NetworkManager se comprueba aqui; dentro solo circula wifinames::Bss
std::optional<wifinames::Bss> accessPoint(const QString &ap) {
    const QDBusMessage r = call(ap, kProps, QStringLiteral("GetAll"), {kNm + QStringLiteral(".AccessPoint")});
    if (!ok(r)) return std::nullopt;
    const QVariantMap p = qdbus_cast<QVariantMap>(r.arguments().constFirst());
    const uint mhz = p.value(QStringLiteral("Frequency")).toUInt();  // la del canal principal (MHz)
    if (mhz == 0) return std::nullopt;
    return wifinames::from_networkmanager(p.value(QStringLiteral("Ssid")).toByteArray().toStdString(), mhz,
                                          p.value(QStringLiteral("Strength")).toInt(),
                                          p.value(QStringLiteral("Bandwidth")).toUInt());
}

std::optional<std::vector<wifinames::Bss>> readNetworkManager() {
    if (!QDBusConnection::systemBus().isConnected()) return std::nullopt;
    const QDBusMessage devices =
        call(QStringLiteral("/org/freedesktop/NetworkManager"), kNm, QStringLiteral("GetDevices"));
    if (!ok(devices)) return std::nullopt;  // sin NetworkManager
    std::optional<std::vector<wifinames::Bss>> out;
    const QString wireless = kNm + QStringLiteral(".Device.Wireless");
    for (const QDBusObjectPath &d : paths(devices)) {
        if (!isWifi(d.path())) continue;
        const QDBusMessage aps = call(d.path(), wireless, QStringLiteral("GetAllAccessPoints"));
        if (!ok(aps)) continue;
        if (!out) out.emplace();
        for (const QDBusObjectPath &ap : paths(aps))
            if (const auto b = accessPoint(ap.path())) out->push_back(*b);
        // otro escaneo para la siguiente vez, sin esperar la respuesta
        QDBusMessage scan = QDBusMessage::createMethodCall(kNm, d.path(), wireless, QStringLiteral("RequestScan"));
        scan.setArguments({QVariantMap()});
        QDBusConnection::systemBus().send(scan);
    }
    return out;
}
}  // namespace

WifiScanner::Source WifiScanner::system() { return readNetworkManager; }
