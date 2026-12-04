// Sin forma de leer la tarjeta WiFi del equipo (ni Windows ni QtDBus): WifiScanner::system no da nombres
#include "wifi_scanner.h"

WifiScanner::Source WifiScanner::system() { return {}; }
