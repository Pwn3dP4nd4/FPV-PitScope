#include "wifi_names.h"

#include <algorithm>
#include <cmath>

namespace wifinames {

namespace {
// Los canales van de 5 en 5 MHz: a menos de la mitad, es ese canal (y no el de al lado, en 2,4 GHz)
constexpr double kChannelTol = 2.5;
}  // namespace

std::string clean_ssid(std::string ssid) {
    if (std::all_of(ssid.begin(), ssid.end(), [](char c) { return c == '\0'; })) ssid.clear();
    return ssid;
}

Bss from_networkmanager(std::string ssid, unsigned mhz, int strength_pct) {
    const int pct = std::clamp(strength_pct, 0, 100);
    return {clean_ssid(std::move(ssid)), double(mhz), -100 + pct * 60 / 100};
}

std::vector<Bss> on_channels(const std::vector<Bss> &all, double first_mhz, double last_mhz) {
    std::vector<Bss> in;
    for (const Bss &b : all)
        if (b.mhz > first_mhz - kChannelTol && b.mhz < last_mhz + kChannelTol) in.push_back(b);
    std::stable_sort(in.begin(), in.end(), [](const Bss &a, const Bss &b) { return a.rssi_dbm > b.rssi_dbm; });
    std::vector<Bss> out;
    for (const Bss &b : in)
        if (std::none_of(out.begin(), out.end(), [&](const Bss &o) { return o.ssid == b.ssid; })) out.push_back(b);
    return out;
}

std::string label(const std::vector<Bss> &nets, const std::string &hidden) {
    std::vector<Bss> named = nets;
    std::stable_partition(named.begin(), named.end(), [](const Bss &b) { return !b.ssid.empty(); });
    constexpr size_t kMaxNames = 2;
    std::string s;
    for (size_t i = 0; i < named.size() && i < kMaxNames; i++) {
        if (i) s += ", ";
        s += named[i].ssid.empty() ? hidden : named[i].ssid;
    }
    if (named.size() > kMaxNames) s += " +" + std::to_string(named.size() - kMaxNames);
    return s;
}

std::vector<double> label_widths(const std::vector<double> &centers, const std::vector<double> &needs,
                                 double max_width, double gap) {
    const auto want = [&](size_t i) { return std::min(needs[i], max_width) / 2; };  // media etiqueta
    // hasta donde puede llegar la i hacia su vecina j: si a j le basta su mitad del hueco, todo lo que j no usa
    const auto toward = [&](size_t i, size_t j) {
        const double d = std::abs(centers[j] - centers[i]);
        const double share = (d - gap) / 2;
        return want(j) <= share ? d - gap - want(j) : share;
    };
    std::vector<double> out;
    for (size_t i = 0; i < centers.size(); i++) {
        double half = want(i);
        if (i > 0) half = std::min(half, toward(i, i - 1));
        if (i + 1 < centers.size()) half = std::min(half, toward(i, i + 1));
        out.push_back(std::max(0.0, 2 * half));
    }
    return out;
}

}  // namespace wifinames
