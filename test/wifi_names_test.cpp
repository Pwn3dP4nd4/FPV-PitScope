// Nombres de las redes WiFi detectadas (src/wifi_names.h): las que ve la tarjeta WiFi del equipo, emparejadas con
// los canales que ha encendido el analizador. Sin adaptador ni tarjeta.
//   wifi_names_test        sale con 1 si algun caso falla
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "wifi_names.h"

namespace {
int failures = 0;

void check(bool ok, const char *what) {
    std::printf("%-70s %s\n", what, ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

void expectLabel(const std::vector<wifinames::Bss> &all, double first, double last, const char *want,
                 const char *what) {
    wifinames::Memory seen(300);
    seen.update(all, 0);
    const std::string got = wifinames::label(wifinames::on_channels(seen.known(), first, last), "(hidden)");
    const bool ok = got == want;
    std::printf("%-70s \"%s\"  %s\n", what, got.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}
}  // namespace

int main() {
    using wifinames::Bss;
    // canal principal en MHz (centro del canal de 20 MHz), RSSI en dBm
    const std::vector<Bss> air = {
        {"Casa_5G", 5745, -60},   // canal 149
        {"Vecino", 5765, -80},    // 153
        {"Bar", 5765, -55},       // 153, mas fuerte
        {"Vecino", 5765, -70},    // otro AP de la misma red (malla): una sola vez
        {"", 5825, -65},          // 165, oculta
        {"Movil", 2437, -50},     // 2,4 GHz, canal 6
        {"Router", 2442, -40},    // canal 7: al lado, no es el 6
    };

    expectLabel(air, 5745, 5745, "Casa_5G", "un canal, una red");
    expectLabel(air, 5765, 5765, "Bar, Vecino", "dos redes: la mas fuerte primero, sin repetir");
    expectLabel(air, 5745, 5765, "Bar, Casa_5G +1", "40 MHz (149-153): todas las del bloque, como mucho dos y +N");
    expectLabel(air, 5825, 5825, "(hidden)", "oculta");
    expectLabel(air, 5785, 5805, "", "nada en esos canales");
    expectLabel(air, 2437, 2437, "Movil", "2,4 GHz: el canal justo, no el de al lado");
    expectLabel({}, 5745, 5745, "", "sin lista (sin tarjeta): nada");

    const std::vector<Bss> both = {{"", 5180, -50}, {"Oficina", 5180, -70}, {"", 5180, -60}};
    expectLabel(both, 5180, 5180, "Oficina, (hidden)", "con nombre y ocultas: primero la de nombre, las ocultas una vez");

    const std::vector<Bss> b = wifinames::on_channels(air, 5745, 5765);
    check(b.size() == 3 && b[0].ssid == "Casa_5G" && b[1].ssid == "Vecino" && b[2].ssid == "Bar",
          "on_channels: en el orden de la lista, cada SSID una vez");

    // las que recuerda (Memory): el analizador recuerda minutos las redes que detecta, y sus nombres igual
    {
        wifinames::Memory seen(300);
        const auto names = [&] { return wifinames::label(wifinames::on_channels(seen.known(), 5745, 5745), ""); };
        check(seen.update({{"Bea", 5745, -62}, {"Ana", 5745, -60}, {"Cai", 5745, -64}}, 0) && names() == "Ana, Bea +1",
              "memoria: la primera vez, de la mas fuerte a la mas floja");
        check(!seen.update({{"Cai", 5745, -57}, {"Bea", 5745, -59}, {"Ana", 5745, -63}}, 10) && names() == "Ana, Bea +1",
              "memoria: la senal baila unos dB: el mismo orden, y no cuenta como cambio");
        check(!seen.update({{"Bea", 5745, -60}}, 20) && names() == "Ana, Bea +1",
              "memoria: un escaneo que no ve dos de ellas: siguen");
        check(seen.update({{"Bea", 5745, -60}, {"Movil", 5745, -30}}, 30) && names() == "Movil, Ana +2",
              "memoria: una nueva mucho mas fuerte: la primera");
        check(seen.update({{"Bea", 5745, -60}}, 311) && names() == "Movil, Bea",
              "memoria: a los 5 min sin verla se olvida (Ana y Cai)");
        check(seen.update({}, 1000) && names().empty(), "memoria: mucho despues (otro analisis): ninguna");
    }

    // el ancho: una red en 40/80/160 MHz lleva su nombre en todos sus canales de 20 MHz, no solo en el principal
    {
        Bss wide{"Casa", 5745, -60};
        wide.above = 60;  // 80 MHz: 149-161
        const std::vector<Bss> w = {wide, {"Bar", 5825, -60}};
        expectLabel(w, 5785, 5805, "Casa", "80 MHz, visto solo 157-161: su nombre");
        expectLabel(w, 5825, 5825, "Bar", "80 MHz: el 165 no es suyo");
        Bss n40{"Pits", 2412, -50};
        n40.above = 20;  // 40 MHz en 2,4 GHz: canales 1 y 5
        expectLabel({n40}, 2432, 2432, "Pits", "2,4 GHz a 40 MHz: tambien en su canal secundario");
        expectLabel({n40}, 2422, 2422, "", "2,4 GHz a 40 MHz: no en uno de en medio");
    }
    // el ancho que anuncian los beacons (Windows): elementos HT Operation (61) y VHT Operation (192)
    {
        const auto span = [](double mhz, std::vector<uint8_t> ies) {
            Bss x{"A", mhz, -60};
            wifinames::set_width_from_ies(x, ies.data(), ies.size());
            return std::pair(x.below, x.above);
        };
        using P = std::pair<double, double>;
        check(span(5745, {}) == P{0, 0}, "beacon sin elementos: 20 MHz");
        check(span(5745, {0, 1, 'A', 61, 2, 149, 0}) == P{0, 0}, "HT sin secundario: 20 MHz");
        check(span(5745, {61, 2, 149, 0x05}) == P{0, 20}, "HT, secundario por encima: 149+153");
        check(span(5765, {61, 2, 153, 0x07}) == P{20, 0}, "HT, secundario por debajo: 153+149");
        check(span(5765, {61, 2, 153, 0x07, 192, 3, 1, 155, 0}) == P{20, 40}, "VHT 80 MHz: 149-161, principal 153");
        check(span(5180, {61, 2, 36, 0x05, 192, 3, 1, 42, 50}) == P{0, 140}, "VHT 160 MHz: 36-64");
        check(span(5180, {61, 2, 36, 0x05, 192, 3, 0, 0, 0}) == P{0, 20}, "VHT sin ancho propio: el del HT");
        check(span(5180, {61, 2, 36, 0x05, 192, 3, 1, 155, 0}) == P{0, 20}, "VHT que no contiene el principal: el del HT");
        check(span(5180, {61, 200, 36, 0x05}) == P{0, 0} && span(5180, {61}) == P{0, 0} && span(5180, {61, 1, 36}) == P{0, 0},
              "elementos cortados: 20 MHz, sin leer fuera");
    }
    // NetworkManager 1.46 da solo los MHz: en 5 GHz el bloque sale de la rejilla; en 2,4 no se sabe el lado
    {
        const auto span = [](unsigned mhz, unsigned bandwidth) {
            const Bss x = wifinames::from_networkmanager("A", mhz, 50, bandwidth);
            return std::pair(x.below, x.above);
        };
        using P = std::pair<double, double>;
        check(span(5765, 80) == P{20, 40}, "NetworkManager, 80 MHz con principal 153: 149-161");
        check(span(5680, 40) == P{20, 0}, "NetworkManager, 40 MHz con principal 136: 132-136");
        check(span(5320, 160) == P{140, 0}, "NetworkManager, 160 MHz con principal 64: 36-64");
        check(span(2437, 40) == P{0, 0} && span(5745, 0) == P{0, 0} && span(5745, 77) == P{0, 0},
              "NetworkManager, 2,4 GHz, sin dato o raro: solo el principal");
    }

    // lo que dan las tarjetas, al entrar
    check(wifinames::clean_ssid(std::string("\0\0\0\0", 4)).empty(), "SSID de ceros: oculta");
    check(wifinames::clean_ssid("Casa") == "Casa", "SSID normal: igual");
    // NetworkManager (Linux) da la senal en % (0-100); se pasa a dBm, aproximado, para ordenar como en Windows
    const Bss nm = wifinames::from_networkmanager("Bar", 5745, 100);
    check(nm.ssid == "Bar" && nm.mhz == 5745 && nm.rssi_dbm == -40, "NetworkManager: 100 % = -40 dBm");
    check(wifinames::from_networkmanager("", 2412, 0).rssi_dbm == -100, "NetworkManager: 0 % = -100 dBm");
    check(wifinames::from_networkmanager("A", 2412, 70).rssi_dbm >
              wifinames::from_networkmanager("B", 2412, 40).rssi_dbm,
          "NetworkManager: mas % = mas fuerte");

    // etiquetas en la grafica (centradas en su grupo): con nombres son largas y no deben pisar a la de al lado.
    // Medido con el adaptador: "WiFi 124-128 · Livebox6-0801, 9D02 +1" encima de "WiFi 132-136", a 125 px
    using W = std::vector<double>;
    check(wifinames::label_widths({100, 400}, {150, 80}, 180, 6) == W{150, 80}, "etiquetas lejos: cada una entera");
    check(wifinames::label_widths({100}, {250}, 180, 6) == W{180}, "etiqueta sola: como mucho el maximo");
    check(wifinames::label_widths({100, 225}, {200, 80}, 180, 6) == W{158, 80},
          "larga junto a corta: la corta entera, la larga hasta ella");
    check(wifinames::label_widths({100, 225}, {180, 180}, 180, 6) == W{119, 119},
          "dos largas juntas: la mitad del hueco cada una");
    bool apart = true;
    const W centers = {50, 120, 135, 260, 300, 520};
    const W needs = {180, 40, 180, 90, 170, 60};
    const W got = wifinames::label_widths(centers, needs, 180, 6);
    for (size_t i = 0; i + 1 < centers.size(); i++)
        apart = apart && centers[i] + got[i] / 2 + 6 <= centers[i + 1] - got[i + 1] / 2 + 1e-9;
    check(apart && got.size() == centers.size(), "varias seguidas: ninguna pisa a la siguiente");
    return failures ? 1 : 0;
}
