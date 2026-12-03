// La lista de AP de la tarjeta WiFi del equipo (WifiScanner::system). Solo la usa la app (src/main.cpp): las pruebas
// y capturas de las ventanas le dan una lista hecha. Windows: la API Native WiFi (wlanapi), sin administrador. En
// otros sistemas aun no: sin nombres.
#include "wifi_scanner.h"

#ifdef _WIN32
#include <windows.h>
#include <wlanapi.h>

#include <algorithm>
#include <memory>

namespace {
// Lo que da la API se comprueba aqui; dentro solo circula wifinames::Bss
wifinames::Bss toBss(const WLAN_BSS_ENTRY &e) {
    const auto *p = reinterpret_cast<const char *>(e.dot11Ssid.ucSSID);
    std::string ssid(p, std::min<ULONG>(e.dot11Ssid.uSSIDLength, DOT11_SSID_MAX_LENGTH));
    // una oculta puede anunciar su nombre con ceros (la longitud del de verdad, sin el texto)
    if (std::all_of(ssid.begin(), ssid.end(), [](char c) { return c == '\0'; })) ssid.clear();
    return {ssid, e.ulChCenterFrequency / 1000.0, int(e.lRssi)};  // kHz: la del canal principal (el de los beacons)
}

// Conexion con el servicio WiFi (WLAN AutoConfig). Si no esta en marcha, se vuelve a intentar en la siguiente
class Wlan {
public:
    Wlan() = default;
    Wlan(const Wlan &) = delete;
    Wlan &operator=(const Wlan &) = delete;
    ~Wlan() { close(); }
    std::optional<std::vector<wifinames::Bss>> poll();

private:
    bool open() {
        DWORD ver = 0;
        if (!h_ && WlanOpenHandle(2, nullptr, &ver, &h_) != ERROR_SUCCESS) h_ = nullptr;
        return h_ != nullptr;
    }
    void close() {
        if (h_) WlanCloseHandle(h_, nullptr);
        h_ = nullptr;
    }
    HANDLE h_ = nullptr;
};

// La lista que ya tiene cada tarjeta (de su ultimo escaneo) y otro escaneo para la siguiente vez (tarda 2-4 s; no
// se espera). nullopt si no hay tarjeta o ninguna deja leer su lista: Windows 11 24H2 contesta ERROR_ACCESS_DENIED
// si las apps de escritorio no tienen permiso de ubicacion
std::optional<std::vector<wifinames::Bss>> Wlan::poll() {
    PWLAN_INTERFACE_INFO_LIST ifs = nullptr;
    if (!open()) return std::nullopt;
    if (WlanEnumInterfaces(h_, nullptr, &ifs) != ERROR_SUCCESS) {
        close();  // el servicio se ha parado: abrir de nuevo la proxima vez
        return std::nullopt;
    }
    std::optional<std::vector<wifinames::Bss>> out;
    for (DWORD i = 0; i < ifs->dwNumberOfItems; i++) {
        const GUID &id = ifs->InterfaceInfo[i].InterfaceGuid;
        PWLAN_BSS_LIST list = nullptr;
        if (WlanGetNetworkBssList(h_, &id, nullptr, dot11_BSS_type_any, FALSE, nullptr, &list) == ERROR_SUCCESS) {
            if (!out) out.emplace();
            for (DWORD k = 0; k < list->dwNumberOfItems; k++) out->push_back(toBss(list->wlanBssEntries[k]));
            WlanFreeMemory(list);
        }
        WlanScan(h_, &id, nullptr, nullptr, nullptr);
    }
    WlanFreeMemory(ifs);
    return out;
}
}  // namespace

WifiScanner::Source WifiScanner::system() {
    auto w = std::make_shared<Wlan>();
    return [w] { return w->poll(); };
}
#else
WifiScanner::Source WifiScanner::system() { return {}; }
#endif
