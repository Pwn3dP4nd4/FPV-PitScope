// Lectura del estado de fpv::Radio (status_json) para la GUI (src/radio_status.cpp), sin adaptador: un estado real
// copiado de radio_sim y la clave de la lista de pilotos (no cambia con la edad de cada uno).
//   radio_status_test        todos los casos; sale con 1 si alguno falla
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>
#include <limits>
#include <string>

#include "radio_status.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-60s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

QJsonObject json(const char *s) { return QJsonDocument::fromJson(QByteArray(s)).object(); }

// radio_sim --scan con FM en R4 (test/radio_sim.cpp), viendolo
const char kWatch[] =
    R"j({"open":true,"usb3":true,"chip":"SIM (recording)","rx_state":"streaming","rx_error":"","last_fault":"",)j"
    R"j("mode":"watch","freq_hz":5.76938e+09,"watch_hz":5.76938e+09,"fs":4e+07,"banks":19535,"dropped":3,)j"
    R"j("decode_dropped":0,"restarts":2,"dsp_load":0.0984338,"decode_load":0.0864649,"watch_msps":40,)j"
    R"j("fallback":false,"snr_db":27.8533,"video":{"locked":true,"lock":1,"std":"NTSC","fps":59.9,"acquisitions":1,)j"
    R"j("losses":0,"rephases":6,"colour":true,"off_mhz":0.38},"test":null,)j"
    R"j("pilots":[{"mhz":5769.38,"name":"R4","std":"NTSC",)j"
    R"j("snr":29.4349,"age_s":16},{"mhz":5843,"name":"R6","snr":20,"age_s":3,"digital":"hdzero","bw":27}]})j";
}  // namespace

int main() {
    const QJsonObject o = json(kWatch);
    const RadioStatus s = radio::parseStatus(o);
    check(s.open && s.usb3 && s.chip == QStringLiteral("SIM (recording)"), "abierto, USB 3, chip");
    check(s.mode == RadioMode::Watch && s.rxState == QStringLiteral("streaming"), "modo y estado del flujo");
    {
        // los modos de fpv::Radio, leidos aqui; uno que esta app no conoce, Unknown
        const auto mode = [](const char *m) {
            return radio::parseStatus(json(qPrintable(QStringLiteral("{\"mode\":\"%1\"}").arg(QLatin1String(m)))))
                .mode;
        };
        check(mode("idle") == RadioMode::Idle && mode("scan") == RadioMode::Scan && mode("watch") == RadioMode::Watch &&
                  mode("test") == RadioMode::Test && mode("survey") == RadioMode::Unknown &&
                  radio::parseStatus({}).mode == RadioMode::Unknown,
              "modo: los de la radio y, si no es ninguno, desconocido");
    }
    check(std::abs(s.watchMHz - 5769.38) < 0.01 && s.msps == 40 && !s.fallback, "viendo 5769,38 MHz a 40 MS/s");
    check(std::abs(s.snrDb - 27.8533) < 1e-3, "SNR");
    check(s.locked && s.lock == 1 && s.videoStd == QStringLiteral("NTSC") && s.colour && s.fps > 59,
          "video: enganchado, NTSC, en color");
    check(s.offMHz && std::abs(*s.offMHz - 0.38) < 1e-6, "el VTX, 0,38 MHz por encima de la sintonia");
    check(!radio::parseStatus(json(R"({"open":true,"video":{"locked":false}})")).offMHz,
          "sin off_mhz: no se sabe donde esta el VTX");
    check(s.dropped == 3 && s.restarts == 2, "perdidos y reinicios");
    check(radio::parseStatus(json(R"({"open":false})")).snrDb == -1, "sin snr_db: -1 (sin medida)");
    check(!s.hdzero, "sin \"kind\": analogico");
    // radio_sim --watch 5658 --hdzero (src/radio/hdz_watch.h), recortado
    const RadioStatus h = radio::parseStatus(json(
        R"j({"open":true,"mode":"watch","watch_hz":5.658e+09,"watch_msps":40,"kind":"hdzero","late_banks":3,)j"
        R"j("missing_packets":1,"restarts":0,"video":{"locked":true,"lock":1,"std":"HDZero 720p60","rate":60,"fps":59.8,"colour":true,)j"
        R"j("evm_db":-24.1,"frames":282,"frames_dropped":4,"queue_dropped":0,"gain_db":12,"level":316}})j"));
    check(h.hdzero && h.locked && h.videoStd == QStringLiteral("HDZero 720p60") && h.fps > 59, "HDZero: viendolo, con imagen");
    check(std::abs(h.evmDb + 24.1) < 1e-6 && h.lateBanks == 3 && h.missingPackets == 1,
          "HDZero: EVM, bancos tarde y paquetes que no llegaron");

    check(h.rate == 60 && !h.unsupported, "HDZero: su modo se decodifica, a 60 imagenes por segundo");
    const RadioStatus u = radio::parseStatus(json(
        R"j({"open":true,"mode":"watch","kind":"hdzero","video":{"locked":false,"std":"HDZero 720p50","unsupported":true}})j"));
    check(u.unsupported && u.videoStd == QStringLiteral("HDZero 720p50"), "HDZero: un modo que no se decodifica");

    const QVector<Pilot> ps = radio::parsePilots(o);
    check(ps.size() == 2, "dos pilotos");
    check(ps.size() == 2 && ps[0].name == QStringLiteral("R4") && ps[0].stdName == QStringLiteral("NTSC") &&
              ps[0].ageS == 16 && !ps[0].isDigital(),
          "R4 analogico, NTSC, visto hace 16 s");
    check(ps.size() == 2 && ps[1].digital == QStringLiteral("hdzero") && ps[1].bwMHz == 27, "R6 HDZero, 27 MHz");

    // la edad sube cada segundo: la lista no se rehace por eso, si por un piloto nuevo o una SNR distinta
    QVector<Pilot> older = ps;
    for (Pilot &p : older) p.ageS += 1;
    check(radio::pilotsKey(older) == radio::pilotsKey(ps), "clave: la edad no cuenta");
    QVector<Pilot> other = ps;
    other[0].snrDb += 2;
    check(radio::pilotsKey(other) != radio::pilotsKey(ps), "clave: otra SNR si");

    // fallos del receptor: desenchufado (se espera a que vuelva) o atascado (se reabre sin parar el analisis)
    using radio::RxFailure;
    const auto failure = [](const char *state, const char *error, RadioMode mode, bool open = true) {
        RadioStatus x;
        x.open = open;
        x.rxState = QString::fromLatin1(state);
        x.rxError = QString::fromLatin1(error);
        x.mode = mode;
        return radio::rxFailure(x);
    };
    const char *const reopen = "re-open after stream faults failed: no adapter found";
    check(failure("streaming", "", RadioMode::Scan) == RxFailure::None, "fallo: en marcha, ninguno");
    check(failure("lost", "adapter lost: x", RadioMode::Scan) == RxFailure::Unplugged, "fallo: perdido, desenchufado");
    check(failure("lost", reopen, RadioMode::Scan) == RxFailure::Stuck,
          "fallo: wifi-sdr no lo reabre al analizar, atascado");
    check(failure("lost", reopen, RadioMode::Watch) == RxFailure::Stuck,
          "fallo: wifi-sdr no lo reabre al ver, atascado");
    check(failure("lost", reopen, RadioMode::Idle) == RxFailure::Unplugged, "fallo: en reposo, se espera a que vuelva");
    check(failure("error", "stream keeps failing: x", RadioMode::Scan) == RxFailure::Stuck,
          "fallo: se rinde, atascado");
    check(failure("error", "x", RadioMode::Idle) == RxFailure::None, "fallo: error en reposo, nada que recuperar");
    check(failure("lost", "adapter lost: x", RadioMode::Scan, false) == RxFailure::None, "fallo: cerrado, ninguno");

    {
        // los contadores (dropped, restarts, late_banks, missing_packets) de un JSON roto: un negativo o uno que no
        // cabe en quint64 no se convierten tal cual (comportamiento indefinido: lo encontro radio_status_fuzz)
        const RadioStatus neg = radio::parseStatus(
            json(R"j({"dropped":-4,"restarts":-1e30,"late_banks":-0.5,"missing_packets":-7})j"));
        check(neg.dropped == 0 && neg.restarts == 0 && neg.lateBanks == 0 && neg.missingPackets == 0,
              "contadores negativos: 0");
        const RadioStatus big = radio::parseStatus(json(R"j({"dropped":1e300,"restarts":2.9e19})j"));
        constexpr quint64 kMax = std::numeric_limits<quint64>::max();
        check(big.dropped == kMax && big.restarts == kMax, "contadores que no caben: el maximo");
        const RadioStatus frac = radio::parseStatus(json(R"j({"dropped":3.7})j"));
        check(frac.dropped == 3, "contador con decimales: la parte entera");
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
