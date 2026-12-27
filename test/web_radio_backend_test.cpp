// WebRadioBackend (src/web_radio_backend.h) con una radio falsa al otro lado del puerto, que cuenta lo que contaria el
// Worker (web/radio/radio_web.cpp): lo que veria la ventana y las ordenes que le llegan a la radio.
//   web_radio_backend_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QElapsedTimer>

#include <cstdio>
#include <string>

#include "web_radio_backend.h"

namespace {
constexpr int kRetryMs = 20;  // en vez de WebRadioBackend::kRetryMs
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-78s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

class FakePort : public RadioPort {
public:
    void open(bool mayAsk) override { opens++, asked = mayAsk; }
    void close() override { closes++; }
    void send(const QByteArray &c) override { sent << c; }
    void status(const QByteArray &fields) { emit event("{\"ev\":\"status\",\"st\":{\"open\":true," + fields + "}}"); }
    int opens = 0, closes = 0;
    bool asked = false;
    QList<QByteArray> sent;
};

struct Rig {
    FakePort *port = new FakePort;
    WebRadioBackend b{port, nullptr, kRetryMs};
    QList<QPair<bool, QString>> opened;
    QStringList lost;
    QList<SurveyData> surveys;
    QList<QVector<Pilot>> pilots;
    RadioStatus last;
    int stops = 0, frames = 0;
    Rig() {
        QObject::connect(&b, &Backend::opened, [this](bool ok, const QString &e) { opened << qMakePair(ok, e); });
        QObject::connect(&b, &Backend::lost, [this](const QString &t) { lost << t; });
        QObject::connect(&b, &Backend::surveyUpdated, [this](const SurveyData &d) { surveys << d; });
        QObject::connect(&b, &Backend::pilotsChanged, [this](const QVector<Pilot> &p) { pilots << p; });
        QObject::connect(&b, &Backend::statusChanged, [this](const RadioStatus &s) { last = s; });
        QObject::connect(&b, &Backend::surveyStopped, [this] { stops++; });
        QObject::connect(&b, &Backend::frameReady, [this] { frames++; });
    }
    void connect() {
        b.setUserAsked(true);
        b.openDevice();
        emit port->openFinished(RadioPort::Open::Ok, {});
    }
    void reopenFails() {  // atascado, y el adaptador, aun enchufado, no se deja abrir
        port->status("\"mode\":\"watch\",\"rx_state\":\"error\"");
        emit port->openFinished(RadioPort::Open::Failed, "LIBUSB_ERROR_BUSY");
    }
    bool opensAgain() const {  // sin que nadie lo pida, en el tiempo de varios intentos
        const int before = port->opens;
        QElapsedTimer t;
        t.start();
        while (port->opens == before && t.elapsed() < 15 * kRetryMs)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        return port->opens > before;
    }
};

const QByteArray kPilots = "\"mode\":\"scan\",\"pilots\":[{\"mhz\":5843.1,\"snr\":31,\"name\":\"R6\",\"std\":\"PAL\"}]";

void opening() {
    Rig r;
    r.b.openDevice();  // al abrir la pagina
    check(r.port->opens == 1 && !r.port->asked, "al abrir la pagina: se busca sin preguntar");
    emit r.port->openFinished(RadioPort::Open::NotFound, {});
    check(r.opened.size() == 1 && !r.opened[0].first && r.opened[0].second.isEmpty(),
          "sin adaptador con permiso y sin pedirlo: no se dice nada");
    r.b.setUserAsked(true);
    r.b.openDevice();
    check(r.port->asked, "con el clic de Conectar: puede preguntar");
    emit r.port->openFinished(RadioPort::Open::NotFound, {});
    check(r.opened.size() == 2 && !r.opened[1].second.isEmpty(), "sin elegir ninguno: se dice");
    r.b.openDevice();
    emit r.port->openFinished(RadioPort::Open::Failed, "LIBUSB_ERROR_ACCESS");
    check(r.opened.size() == 3 && r.opened[2].second.contains("LIBUSB_ERROR_ACCESS"), "si no se abre: con el motivo");
    r.b.openDevice();
    r.b.closeDevice();
    const int closes = r.port->closes;
    emit r.port->openFinished(RadioPort::Open::Ok, {});
    check(r.port->closes == closes + 1 && r.opened.size() == 3, "cerrado mientras se abria: se cierra al llegar");
}

void surveying() {
    Rig r;
    r.b.setSurveyMemory(7.5);
    r.b.setSurveyShots({{5830, 5850}});
    check(r.port->sent.isEmpty(), "cerrado: no se le manda nada");
    r.connect();
    check(r.port->sent.contains("memory 7.5") && r.port->sent.contains("shots 5830.000 5850.000"),
          "al abrir: los ajustes puestos antes");
    r.b.startSurvey(5470, 5950);
    check(r.port->sent.last() == "survey 5470.000 5950.000", "analizar: la banda, a la radio");
    r.port->status(kPilots);
    check(r.pilots.isEmpty(), "analizando: la lista de pilotos del video no se toca");
    emit r.port->picture(RadioPort::Picture::Shot, QImage(720, 576, QImage::Format_RGBX8888), 5843, 30);
    emit r.port->event("{\"ev\":\"survey\",\"sweeps\":3,\"floor\":41.5,\"clipped\":[5840],"
                       "\"bins\":[[5843,20.5,31.5,0.9,7,30.5,19.5],[5844,1,2,0,8,1.5,0.5]]}");
    check(r.surveys.size() == 1, "un espectro, una actualizacion");
    const SurveyData d = r.surveys.value(0);
    check(d.sweeps == 3 && d.floorDb == 41.5 && d.clippedMHz == QVector<double>{5840}, "barridos, suelo y saturacion");
    check(d.bins.size() == 2 && d.bins[0].mhz == 5843 && d.bins[0].meanDb == 20.5f && d.bins[0].peakDb == 31.5f &&
              d.bins[0].duty == 0.9f && d.bins[0].seq == 7 && d.bins[0].lastPeakDb == 30.5f &&
              d.bins[0].lastMeanDb == 19.5f,
          "cada punto del espectro, con lo suyo");
    check(d.pilots.size() == 1 && d.pilots[0].name == "R6" && d.shots.size() == 1 && d.shots[0].freqMHz == 5843,
          "con los pilotos y sus imagenes");
    r.b.stopSurvey();
    check(r.stops == 1 && r.port->sent.last() == "idle", "parar: la radio en reposo y una respuesta");
    emit r.port->event("{\"ev\":\"survey\",\"sweeps\":4,\"bins\":[]}");
    check(r.surveys.size() == 1, "parado: el espectro que venia de camino no cuenta");
    r.b.stopSurvey();
    check(r.stops == 2, "parar otra vez: tambien contesta");
    r.b.startSurvey(5470, 5950);
    r.b.watch(5843);
    check(r.stops == 3 && r.port->sent.last() == "watch 5843.000 0", "ver un canal para el analisis en marcha");
}

void pilotList() {
    Rig r;
    r.connect();
    r.port->status(kPilots);
    r.port->status(kPilots);
    check(r.last.open && r.last.mode == RadioMode::Scan && r.pilots.size() == 1, "los pilotos, solo si cambian");
    r.b.startScan();
    r.port->status(kPilots);
    check(r.pilots.size() == 2, "al escanear otra vez, aunque sean los mismos");
    emit r.port->picture(RadioPort::Picture::Video, QImage(720, 576, QImage::Format_RGBX8888), 0, 0);
    check(r.frames == 1, "el video llega a la ventana");
}

void losing() {
    Rig r;
    r.connect();
    r.b.startSurvey(5470, 5950);
    r.port->status("\"mode\":\"scan\",\"rx_state\":\"lost\"");
    check(r.lost.size() == 1 && !r.last.open && r.stops == 1, "desenchufado: se dice y el analisis se para");
    emit r.port->plugged();
    check(r.port->opens == 2 && !r.port->asked, "al volver a enchufarlo: se abre solo");
    emit r.port->openFinished(RadioPort::Open::Ok, {});
    check(r.opened.size() == 2 && r.port->sent.count("survey 5470.000 5950.000") == 1, "y queda en reposo");
    r.b.watch(5843);
    r.port->status("\"mode\":\"watch\",\"rx_state\":\"error\"");
    check(r.port->closes == 2 && r.port->opens == 3 && r.lost.size() == 1, "atascado: se cierra y se vuelve a abrir");
    emit r.port->openFinished(RadioPort::Open::Ok, {});
    check(r.port->sent.last() == "watch 5843.000 0", "y sigue viendo el mismo canal");
    r.port->status("\"mode\":\"watch\",\"rx_state\":\"error\"");
    check(r.port->opens == 3, "atascado otra vez enseguida: se espera");
    r.b.closeDevice();
    emit r.port->plugged();
    check(r.port->opens == 3, "desconectado a mano: enchufar no lo abre desde aqui");
}

void retrying() {
    Rig r;
    r.connect();
    r.b.watch(5843);
    r.reopenFails();
    check(r.lost.size() == 1 && r.lost[0].contains("LIBUSB_ERROR_BUSY"), "no se puede reabrir: se dice con el motivo");
    check(r.opensAgain() && !r.port->asked, "y se vuelve a intentar solo, sin preguntar");
    check(!r.opensAgain(), "sin otro intento mientras no acabe el que esta en marcha");
    emit r.port->openFinished(RadioPort::Open::Failed, "LIBUSB_ERROR_BUSY");
    check(r.opensAgain(), "si falla otra vez, otro intento");
    emit r.port->openFinished(RadioPort::Open::Ok, {});
    check(r.opened.size() == 2 && r.port->sent.last() == "watch 5843.000 0", "al abrirse, sigue viendo el mismo canal");
    check(!r.opensAgain(), "reconectado: no se intenta mas");
}

void retryingStops() {
    Rig closed;
    closed.connect();
    closed.reopenFails();
    closed.b.closeDevice();
    check(!closed.opensAgain(), "desconectado a mano: no se intenta mas");

    Rig unplugged;
    unplugged.connect();
    unplugged.reopenFails();
    check(unplugged.opensAgain(), "desenchufado entre intentos: el siguiente no lo encuentra");
    emit unplugged.port->openFinished(RadioPort::Open::NotFound, "No adapter");
    check(!unplugged.opensAgain(), "y no se intenta mas");
    check(!unplugged.lost.last().contains("retrying"), "ni se dice que se reintenta");
    emit unplugged.port->plugged();
    emit unplugged.port->openFinished(RadioPort::Open::Ok, {});
    check(unplugged.opened.size() == 2 && unplugged.opened.last().first, "al volver a enchufarlo: se abre solo");

    Rig replugged;
    replugged.connect();
    replugged.reopenFails();
    const int opens = replugged.port->opens;
    emit replugged.port->plugged();
    check(replugged.port->opens == opens + 1 && !replugged.opensAgain(),
          "enchufado antes del intento: se abre una vez");

    Rig asked;
    asked.connect();
    asked.reopenFails();
    asked.b.openDevice();
    check(asked.port->asked && !asked.opensAgain(), "Conectar a mano sustituye a los intentos");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    opening();
    surveying();
    pilotList();
    losing();
    retrying();
    retryingStops();
    std::printf(failures ? "%d FALLOS\n" : "todo bien\n", failures);
    return failures ? 1 : 0;
}
