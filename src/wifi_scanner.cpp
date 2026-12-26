#include "wifi_scanner.h"

#include "log.h"

WifiScanner::WifiScanner(Source source, QObject *parent) : QObject(parent), source_(std::move(source)) {
    clock_.start();
    timer_.setInterval(kPollMs);
    connect(&timer_, &QTimer::timeout, this, &WifiScanner::poll);
}

void WifiScanner::setActive(QObject *who, bool on) {
    const bool was = !users_.isEmpty();
    if (on) users_.insert(who);
    else users_.remove(who);
    if (!was && !users_.isEmpty()) {
        poll();
        timer_.start();
    } else if (was && users_.isEmpty()) {
        timer_.stop();
    }
}

void WifiScanner::poll() {
    std::optional<std::vector<wifinames::Bss>> got = source_ ? source_() : std::nullopt;
    if (got.has_value() != available_)
        KP_LOGI("wifi card: %s", got ? "reading the networks it sees" : "not available (no card, or no access)");
    available_ = got.has_value();
    if (!got) {  // ya no se puede leer: sin nombres
        const bool had = !nets_.known().empty();
        nets_ = wifinames::Memory(advisor::kWifiHoldS);
        if (had) emit changed();
        return;
    }
    if (nets_.update(std::move(*got), clock_.elapsed() / 1000.0)) emit changed();
}

QString WifiScanner::names(double firstMhz, double lastMhz) const {
    return QString::fromStdString(
        wifinames::label(wifinames::on_channels(nets_.known(), firstMhz, lastMhz), tr("hidden network").toStdString()));
}
