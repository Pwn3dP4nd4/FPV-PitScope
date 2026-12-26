#include "wifi_names.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace wifinames {

namespace {
// Los canales van de 5 en 5 MHz: a menos de la mitad, es ese canal (y no el de al lado, en 2,4 GHz)
constexpr double kChannelTol = 2.5;
constexpr double kChannelMhz = 20;

bool on_any(const Bss &b, double first_mhz, double last_mhz) {
    for (double c = b.mhz - b.below; c <= b.mhz + b.above; c += kChannelMhz)
        if (c > first_mhz - kChannelTol && c < last_mhz + kChannelTol) return true;
    return false;
}

// un canal de width_mhz centrado en centre_mhz; false (y no cambia) si el principal no es uno de los suyos
bool set_span(Bss &b, double centre_mhz, double width_mhz) {
    const double below = b.mhz - (centre_mhz - width_mhz / 2 + kChannelMhz / 2);
    const double above = width_mhz - kChannelMhz - below;
    if (below < 0 || above < 0 || std::fmod(below, kChannelMhz) != 0) return false;
    b.below = below;
    b.above = above;
    return true;
}

// lo mismo que hace que cambie una etiqueta: la senal, no
bool same_net(const Bss &a, const Bss &b) {
    return a.ssid == b.ssid && a.mhz == b.mhz && a.below == b.below && a.above == b.above;
}
}  // namespace

std::string clean_ssid(std::string ssid) {
    if (std::all_of(ssid.begin(), ssid.end(), [](char c) { return c == '\0'; })) ssid.clear();
    return ssid;
}

Bss from_networkmanager(std::string ssid, unsigned mhz, int strength_pct, unsigned bandwidth_mhz) {
    const int pct = std::clamp(strength_pct, 0, 100);
    Bss b{clean_ssid(std::move(ssid)), double(mhz), -100 + pct * 60 / 100};
    // los bloques de 40, 80 y 160 MHz de 5 GHz empiezan en el canal 36, el 100 o el 149. En 2,4 GHz el secundario
    // puede ir a cualquiera de los dos lados y no lo dice
    if (mhz < 5180 || (bandwidth_mhz != 40 && bandwidth_mhz != 80 && bandwidth_mhz != 160)) return b;
    const unsigned grid = mhz >= 5745 ? 5745 : mhz >= 5500 ? 5500 : 5180;
    const unsigned start = grid + (mhz - grid) / bandwidth_mhz * bandwidth_mhz;
    set_span(b, start - kChannelMhz / 2 + bandwidth_mhz / 2.0, bandwidth_mhz);
    return b;
}

void set_width_from_ies(Bss &b, const uint8_t *ies, size_t n) {
    constexpr uint8_t kHtOperation = 61, kVhtOperation = 192;  // IEEE 802.11, elementos del beacon
    const uint8_t *ht = nullptr, *vht = nullptr;
    for (size_t i = 0; i + 2 <= n && i + 2 + ies[i + 1] <= n; i += 2 + ies[i + 1]) {
        if (ies[i] == kHtOperation && ies[i + 1] >= 2) ht = ies + i + 2;
        if (ies[i] == kVhtOperation && ies[i + 1] >= 3) vht = ies + i + 2;
    }
    const auto centre = [](int channel) { return 5000.0 + 5 * channel; };
    if (vht && vht[0] == 1) {  // 80 MHz en vht[1]; con otro centro a 8 canales, 160 MHz en vht[2]
        const bool wide = vht[2] != 0 && std::abs(vht[2] - vht[1]) == 8;
        if (set_span(b, centre(wide ? vht[2] : vht[1]), wide ? 160 : 80)) return;
    } else if (vht && vht[0] == 2) {  // 160 MHz, la forma antigua
        if (set_span(b, centre(vht[1]), 160)) return;
    }
    const int secondary = ht ? ht[1] & 3 : 0;
    if (secondary == 1) b.above = kChannelMhz;
    if (secondary == 3) b.below = kChannelMhz;
}

bool Memory::update(std::vector<Bss> now, double t_s) {
    const std::vector<Bss> before = known();
    std::stable_sort(now.begin(), now.end(), [](const Bss &a, const Bss &b) { return a.rssi_dbm > b.rssi_dbm; });
    for (Bss &b : now) {
        const auto it = std::find_if(nets_.begin(), nets_.end(), [&](const Entry &e) {
            return e.net.ssid == b.ssid && e.net.mhz == b.mhz;
        });
        if (it == nets_.end()) nets_.push_back({std::move(b), t_s});
        else if (it->last_s < t_s) *it = {std::move(b), t_s};  // varios AP iguales en un escaneo: el mas fuerte
    }
    nets_.erase(std::remove_if(nets_.begin(), nets_.end(), [&](const Entry &e) { return t_s - e.last_s > hold_s_; }),
                nets_.end());
    for (size_t i = 1; i < nets_.size(); i++)
        for (size_t k = i; k > 0 && nets_[k].net.rssi_dbm >= nets_[k - 1].net.rssi_dbm + kSwapDb; k--)
            std::swap(nets_[k], nets_[k - 1]);
    const std::vector<Bss> after = known();
    return !std::equal(before.begin(), before.end(), after.begin(), after.end(), same_net);
}

std::vector<Bss> Memory::known() const {
    std::vector<Bss> out;
    for (const Entry &e : nets_) out.push_back(e.net);
    return out;
}

std::vector<Bss> on_channels(const std::vector<Bss> &all, double first_mhz, double last_mhz) {
    std::vector<Bss> out;
    for (const Bss &b : all)
        if (on_any(b, first_mhz, last_mhz) &&
            std::none_of(out.begin(), out.end(), [&](const Bss &o) { return o.ssid == b.ssid; })) out.push_back(b);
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
