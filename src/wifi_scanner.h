// Redes WiFi que ve la tarjeta WiFi del equipo (no el adaptador): sus nombres para las que detecta el analizador
// (src/wifi_names.h). Solo pregunta mientras algun analizador esta en marcha, cada kPollMs. Si el equipo no tiene
// tarjeta, el servicio WiFi esta parado o el sistema no deja leer la lista (Windows 11 24H2 pide permiso de
// ubicacion), no hay nombres y todo sigue como sin esto.
#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>
#include <vector>

#include "channel_advisor.h"  // kWifiHoldS
#include "wifi_names.h"

class WifiScanner : public QObject {
    Q_OBJECT
public:
    // La lista de AP que ve la tarjeta; nullopt = no hay tarjeta o no se puede leer. Se llama en el hilo de la GUI:
    // tiene que volver en seguida (la de Windows lee la ultima lista de la tarjeta y le pide otra para la siguiente)
    using Source = std::function<std::optional<std::vector<wifinames::Bss>>()>;
    // la de este sistema: Windows (wifi_scanner_win.cpp), Linux con NetworkManager (wifi_scanner_nm.cpp); si no, vacia
    static Source system();

    explicit WifiScanner(Source source, QObject *parent = nullptr);
    // who empieza o deja de analizar: mientras haya alguno, se pregunta (la primera vez, en seguida)
    void setActive(QObject *who, bool on);
    // un analizador (runningChanged, isRunning): pregunta mientras esta en marcha
    template <class W>
    void follow(W *w) {
        connect(w, &W::runningChanged, this, [this, w](bool on) { setActive(w, on); });
        connect(w, &QObject::destroyed, this, [this, w] { setActive(w, false); });
        if (w->isRunning()) setActive(w, true);
    }
    // "Casa_5G, Bar +1" para los AP con algun canal entre esos (centros, MHz); "" si ninguno
    QString names(double firstMhz, double lastMhz) const;

signals:
    void changed();  // otros nombres

private:
    void poll();
    static constexpr int kPollMs = 10000;  // Windows tarda 2-4 s en escanear; los AP no cambian tan deprisa
    Source source_;
    QTimer timer_;
    QSet<QObject *> users_;
    QElapsedTimer clock_;
    // las redes detectadas se recuerdan kWifiHoldS: sus nombres, lo mismo (aunque un escaneo de la tarjeta no las vea)
    wifinames::Memory nets_{advisor::kWifiHoldS};
    bool available_ = false;
};
