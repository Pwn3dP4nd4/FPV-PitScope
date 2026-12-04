// Nombres de las redes WiFi que detecta el analizador, con lo que ve la tarjeta WiFi del equipo (src/wifi_scanner.h).
// El analizador solo ve la forma de la senal; la tarjeta lee los beacons de cada AP: su SSID y su canal principal.
// Un AP emite los beacons solo en su canal principal (channel_advisor.h, Wifi): se empareja por ese canal.
#pragma once
#include <string>
#include <vector>

namespace wifinames {

struct Bss {             // un AP que ve la tarjeta del equipo
    std::string ssid;    // UTF-8; "" = oculta
    double mhz = 0;      // centro de su canal principal de 20 MHz
    int rssi_dbm = -100;
};

// ---- lo que dan las tarjetas se comprueba al entrar (src/wifi_scanner_nm.cpp, src/wifi_scanner_win.cpp) ----
// Una oculta puede anunciar su nombre con ceros (la longitud del de verdad, sin el texto): "", como las demas
std::string clean_ssid(std::string ssid);
// NetworkManager (Linux) da la senal en % (0-100), no en dBm: se pasa a dBm, aproximado (lineal de -100 a -40, el
// tramo que NetworkManager reparte en su %), para ordenar igual que con Windows
Bss from_networkmanager(std::string ssid, unsigned mhz, int strength_pct);

// Los AP cuyo canal principal cae entre los canales first_mhz y last_mhz (centros, inclusive): del mas fuerte al
// mas flojo, una vez cada SSID (varios AP de una misma red) y las ocultas como una sola
std::vector<Bss> on_channels(const std::vector<Bss> &all, double first_mhz, double last_mhz);

// Para una etiqueta: como mucho dos nombres, con nombre antes que ocultas, y "+N" por el resto. "" si no hay ninguna
std::string label(const std::vector<Bss> &nets, const std::string &hidden);

// Para dibujar las etiquetas centradas en sus grupos (centros en px, de izquierda a derecha): el ancho de cada una
// (lo que necesita, como mucho max_width) sin pisar a sus vecinas, con gap entre ellas. Junto a una corta, la larga
// usa el sitio que la corta no necesita; dos largas se reparten el hueco
std::vector<double> label_widths(const std::vector<double> &centers, const std::vector<double> &needs,
                                 double max_width, double gap);

}  // namespace wifinames
