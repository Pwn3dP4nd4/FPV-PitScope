#include "wifi_scanner.h"

#include "log.h"

WifiScanner::WifiScanner(Source source, QObject *parent) : QObject(parent), source_(std::move(source)) {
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
    std::vector<wifinames::Bss> now = got ? std::move(*got) : std::vector<wifinames::Bss>{};
    const auto same = [](const wifinames::Bss &a, const wifinames::Bss &b) {
        return a.ssid == b.ssid && a.mhz == b.mhz && a.rssi_dbm == b.rssi_dbm;
    };
    if (std::equal(now.begin(), now.end(), bss_.begin(), bss_.end(), same)) return;
    bss_ = std::move(now);
    emit changed();
}

QString WifiScanner::names(double firstMhz, double lastMhz) const {
    return QString::fromStdString(
        wifinames::label(wifinames::on_channels(bss_, firstMhz, lastMhz), tr("hidden network").toStdString()));
}
