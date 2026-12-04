// Nombres de las redes WiFi detectadas (src/wifi_names.h): las que ve la tarjeta WiFi del equipo, emparejadas con
// los canales que ha encendido el analizador. Sin adaptador ni tarjeta.
//   wifi_names_test        sale con 1 si algun caso falla
#include <cstdio>
#include <string>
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
    const std::string got = wifinames::label(wifinames::on_channels(all, first, last), "(hidden)");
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
    check(b.size() == 3 && b[0].ssid == "Bar" && b[1].ssid == "Casa_5G" && b[2].ssid == "Vecino" &&
              b[2].rssi_dbm == -70,
          "on_channels: por RSSI, cada SSID con su AP mas fuerte");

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
