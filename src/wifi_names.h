// Nombres de las redes WiFi que detecta el analizador, con lo que ve la tarjeta WiFi del equipo (src/wifi_scanner.h).
// El analizador solo ve la forma de la senal; la tarjeta lee los beacons de cada AP: su SSID y su canal principal.
// Un AP emite los beacons solo en su canal principal (channel_advisor.h, Wifi), pero con trafico ocupa todo su ancho:
// se empareja por cualquiera de sus canales de 20 MHz.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wifinames {

struct Bss {             // un AP que ve la tarjeta del equipo
    std::string ssid;    // UTF-8; "" = oculta
    double mhz = 0;      // centro de su canal principal de 20 MHz
    int rssi_dbm = -100;
    double below = 0, above = 0;  // MHz que ocupa ademas, por debajo y por encima de su principal (40, 80, 160 MHz)
};

// ---- lo que dan las tarjetas se comprueba al entrar (src/wifi_scanner_nm.cpp, src/wifi_scanner_win.cpp) ----
// Una oculta puede anunciar su nombre con ceros (la longitud del de verdad, sin el texto): "", como las demas
std::string clean_ssid(std::string ssid);
// NetworkManager (Linux) da la senal en % (0-100), no en dBm: se pasa a dBm, aproximado (lineal de -100 a -40, el
// tramo que NetworkManager reparte en su %), para ordenar igual que con Windows. bandwidth_mhz: el ancho que anuncia
// (desde NetworkManager 1.46; 0 = no lo dice); en 5 GHz, su sitio sale de la rejilla de canales
Bss from_networkmanager(std::string ssid, unsigned mhz, int strength_pct, unsigned bandwidth_mhz = 0);
// El ancho que anuncia el AP en los elementos de su beacon (Windows): HT Operation y VHT Operation. Sin ellos, o si no
// cuadran con su canal principal, solo ese
void set_width_from_ies(Bss &b, const uint8_t *ies, size_t n);

// Las redes que ha visto la tarjeta, tambien las que no salen en su ultimo escaneo: hasta hold_s despues de la ultima
// vez. En orden, de la mas fuerte a la mas floja, pero sin bailar: una solo adelanta a otra si le saca kSwapDb
class Memory {
public:
    explicit Memory(double hold_s) : hold_s_(hold_s) {}
    bool update(std::vector<Bss> now, double t_s);  // true = otras redes, otro ancho u otro orden (no otra senal)
    std::vector<Bss> known() const;

private:
    static constexpr int kSwapDb = 10;  // de un escaneo a otro, la senal del mismo AP cambia unos dB
    struct Entry {
        Bss net;
        double last_s;
    };
    double hold_s_;
    std::vector<Entry> nets_;
};

// Los AP con algun canal de 20 MHz entre first_mhz y last_mhz (centros, inclusive), en el orden de la lista: una vez
// cada SSID (varios AP de una misma red) y las ocultas como una sola
std::vector<Bss> on_channels(const std::vector<Bss> &all, double first_mhz, double last_mhz);

// Para una etiqueta: como mucho dos nombres, con nombre antes que ocultas, y "+N" por el resto. "" si no hay ninguna
std::string label(const std::vector<Bss> &nets, const std::string &hidden);

// Para dibujar las etiquetas centradas en sus grupos (centros en px, de izquierda a derecha): el ancho de cada una
// (lo que necesita, como mucho max_width) sin pisar a sus vecinas, con gap entre ellas. Junto a una corta, la larga
// usa el sitio que la corta no necesita; dos largas se reparten el hueco
std::vector<double> label_widths(const std::vector<double> &centers, const std::vector<double> &needs,
                                 double max_width, double gap);

}  // namespace wifinames
