// C5Backend (src/c5_backend.h) con un ESP32-C5 falso (FakeC5) que contesta como el firmware ESPsoup: a INFO, CAPS,
// FWOPT? y GAIN, sus lineas; a cada SWEEP, el siguiente barrido de una captura real (test/data/c5_sweep_r1.raw: 5
// barridos 5640..5960 MHz, R1 encendido). Mira lo que veria la ventana: sus signals y lo que se le manda a la placa.
//   c5_backend_test        todos los casos; sale con 1 si alguno falla
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>

#include "c5_backend.h"
#include "serial_link.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// Los barridos de una captura, cada uno con su "END SWEEP ...\n"
QList<QByteArray> recordedSweeps(const char *file) {
    std::ifstream f(file, std::ios::binary);
    const QByteArray raw = QByteArray::fromStdString(std::string(std::istreambuf_iterator<char>(f), {}));
    QList<QByteArray> out;
    for (qsizetype pos = 0, end; (end = raw.indexOf("END SWEEP", pos)) >= 0; pos = end) {
        end = raw.indexOf('\n', end) + 1;
        out.push_back(raw.mid(pos, end - pos));
    }
    return out;
}

// Un ESP32-C5 con ESPsoup en el otro lado del cable. Lo que contesta va llegando como por un puerto de verdad: despues,
// en el bucle de eventos (o al esperarlo con waitForReadyRead), un trozo cada vez
class FakeC5 : public SerialLink {
public:
    bool present = true;  // hay placa
    QByteArray info = "C5SDR 1 ESP32-C5 rev0.1", caps = "CAPS SPEC SWEEP GAIN", fwopt = "FWOPT espsoup-0.3";
    QList<QByteArray> sweeps = recordedSweeps(KP_TEST_DATA "/c5_sweep_r1.raw");
    int errSweeps = 0;        // los primeros SWEEP contestan ERR
    bool splitReplies = false;  // cada respuesta de texto, en dos lecturas
    QList<QByteArray> sent;   // las lineas que le llegaron
    bool sweepsMuted = false;  // los SWEEP no contestan (un barrido que no acaba)

    Open open() override {
        if (!present) return Open::NotFound;
        open_ = true;
        return Open::Ok;
    }
    void close() override { open_ = false; }
    bool isOpen() const override { return open_; }
    QString portName() const override { return QStringLiteral("fake0"); }
    QString errorString() const override { return error_; }
    void write(const QByteArray &data) override {
        in_ += data;
        for (qsizetype nl; (nl = in_.indexOf('\n')) >= 0; in_.remove(0, nl + 1)) answer(in_.left(nl));
    }
    QByteArray readAll() override { return std::exchange(rx_, {}); }
    bool waitForReadyRead(int) override {
        if (pending_.isEmpty()) return false;
        rx_ += pending_.takeFirst();
        return true;
    }
    void unplug() {
        open_ = false;
        error_ = QStringLiteral("unplugged");
        emit lost();
    }

private:
    void reply(const QByteArray &bytes) {
        if (splitReplies && bytes.size() > 2) {
            pending_ << bytes.left(bytes.size() / 2) << bytes.mid(bytes.size() / 2);
        } else {
            pending_ << bytes;
        }
        QTimer::singleShot(0, this, [this] {  // como un puerto: llega luego, no dentro de write()
            if (pending_.isEmpty()) return;
            while (!pending_.isEmpty()) rx_ += pending_.takeFirst();
            emit readyRead();
        });
    }
    void answer(const QByteArray &line) {
        sent << line;
        if (line == "INFO") reply(info + '\n');
        else if (line == "CAPS") reply(caps + '\n');
        else if (line == "FWOPT?") reply(fwopt + '\n');
        else if (line.startsWith("GAIN ")) reply("OK\n");
        else if (line.startsWith("SWEEP ") && errSweeps > 0) --errSweeps, reply("ERR busy\n");
        else if (line.startsWith("SWEEP ") && !sweepsMuted) reply(sweeps[next_++ % sweeps.size()]);
    }

    bool open_ = false;
    QString error_;
    QByteArray in_, rx_;
    QList<QByteArray> pending_;
    int next_ = 0;
};

// Lo que la ventana recibe del backend
struct Seen {
    int opened = 0;
    bool ok = false;
    QString error, message, lost;
    RadioStatus status;
    int statuses = 0, updates = 0, stopped = 0;
    SurveyData last;

    explicit Seen(C5Backend &b) {
        QObject::connect(&b, &Backend::opened, [this](bool o, const QString &e) { ++opened, ok = o, error = e; });
        QObject::connect(&b, &Backend::message, [this](const QString &m) { message = m; });
        QObject::connect(&b, &Backend::lost, [this](const QString &m) { lost = m; });
        QObject::connect(&b, &Backend::statusChanged, [this](const RadioStatus &s) { status = s, ++statuses; });
        QObject::connect(&b, &Backend::surveyUpdated, [this](const SurveyData &d) { last = d, ++updates; });
        QObject::connect(&b, &Backend::surveyStopped, [this] { ++stopped; });
    }
};

// El bucle de eventos hasta que se cumpla done, como mucho ms
bool spinUntil(const std::function<bool()> &done, int ms) {
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return done();
}

int count(const QList<QByteArray> &sent, const QByteArray &prefix) {
    return int(std::count_if(sent.begin(), sent.end(), [&](const QByteArray &l) { return l.startsWith(prefix); }));
}

// Conectado y listo: lo que hay que hacer en casi todos los casos
bool openOk(C5Backend &b, Seen &seen) {
    b.openDevice();
    return spinUntil([&] { return seen.opened > 0; }, 3000) && seen.ok;
}

void opens() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    check(openOk(b, seen), "apertura: opened(true)");
    check(seen.error.isEmpty(), "apertura: sin error");
    check(link->sent == QList<QByteArray>({"STOP", "INFO", "CAPS", "FWOPT?", "GAIN MANUAL 60"}),
          "apertura: STOP, INFO, CAPS, FWOPT?, GAIN MANUAL 60");
    check(seen.status.open && seen.status.chip == QLatin1String("esp32c5") && seen.status.mode == QLatin1String("idle"),
          "apertura: estado abierto, esp32c5, idle");
    check(seen.message.contains(QLatin1String("fake0")) && seen.message.contains(QLatin1String("espsoup-0.3")),
          "apertura: el aviso dice el puerto y el firmware");
    b.openDevice();
    spinUntil([&] { return seen.opened > 1; }, 1000);
    check(seen.opened == 2 && seen.ok && link->sent.size() == 5, "abrir otra vez ya abierta: opened(true) sin ordenes");
}

void noBoard() {
    auto *link = new FakeC5;
    link->present = false;
    C5Backend b(link);
    Seen seen(b);
    check(!openOk(b, seen) && seen.opened == 1, "sin placa: opened(false)");
    check(seen.error.contains(QLatin1String("No ESP32-C5 found")), "sin placa: el error lo dice");
    check(link->sent.isEmpty(), "sin placa: no se manda nada");
}

void splitReplies() {
    auto *link = new FakeC5;
    link->splitReplies = true;  // medido: CAPS llega a veces en dos lecturas
    C5Backend b(link);
    Seen seen(b);
    check(openOk(b, seen), "respuestas partidas en dos lecturas: abre");
    check(seen.message.contains(QLatin1String("espsoup-0.3")), "respuestas partidas: firmware entero");
}

void noSweepFirmware() {
    auto *link = new FakeC5;
    link->caps = "CAPS SPEC GAIN";
    C5Backend b(link);
    Seen seen(b);
    check(!openOk(b, seen) && seen.opened == 1, "firmware sin SWEEP: opened(false)");
    check(seen.error.contains(QLatin1String("compatible firmware")) && seen.error.contains(QLatin1String("fake0")),
          "firmware sin SWEEP: el error lo dice, con el puerto");
    check(!link->isOpen(), "firmware sin SWEEP: puerto cerrado");
    check(count(link->sent, "GAIN") == 0, "firmware sin SWEEP: no se toca la ganancia");
}

void otherBoard() {
    auto *link = new FakeC5;
    link->info = "hola";  // no contesta C5SDR
    C5Backend b(link);
    Seen seen(b);
    check(!openOk(b, seen) && seen.error.contains(QLatin1String("compatible firmware")), "otra placa: opened(false)");
    check(!link->isOpen(), "otra placa: puerto cerrado");
}

void surveys() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(5630, 5970);
    check(spinUntil([&] { return seen.updates > 0; }, 3000), "analizador: llega el espectro");
    check(!link->sent.isEmpty() && link->sent.contains("SWEEP 5640 5960 20 0 256 8"),
          "analizador: SWEEP con los centros lo+10..hi-10");
    bool r1 = false;
    for (const auto &p : seen.last.pilots)
        r1 = r1 || (p.name == QLatin1String("R1") && std::fabs(p.freqMHz - 5658) < 2);
    check(r1, "analizador: el VTX de la captura, R1 en 5658");
    check(!seen.last.bins.isEmpty() && seen.last.bins.front().mhz < 5640 && seen.last.bins.back().mhz > 5960,
          "analizador: el espectro cubre la banda");
    // sigue barriendo: un SWEEP tras otro, mientras dure
    check(spinUntil([&] { return seen.last.sweeps >= 1; }, 5000), "analizador: completa barridos del analizador");
    const int sweeps = count(link->sent, "SWEEP ");
    b.stopSurvey();
    check(seen.stopped == 1, "parar: surveyStopped");
    check(link->sent.back() == "STOP", "parar: STOP a la placa");
    const int updates = seen.updates;
    spinUntil([] { return false; }, 200);
    check(seen.updates == updates && count(link->sent, "SWEEP ") == sweeps, "parado: ni espectro ni mas SWEEP");
}

void band24() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(2400, 2480);
    check(seen.stopped == 1 && seen.message.contains(QLatin1String("2.4 GHz")),
          "2,4 GHz: aun no (receivers::canDo), se para y lo dice");
    check(count(link->sent, "SWEEP ") == 0, "2,4 GHz: no se barre");
}

void errRetries() {
    auto *link = new FakeC5;
    link->errSweeps = 1;  // el C5 contesta ERR al primero: tras el watchdog, otro
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(5630, 5970);
    check(spinUntil([&] { return seen.updates > 0; }, 5000), "ERR: tras el watchdog se pide otro y llega el espectro");
    check(count(link->sent, "SWEEP ") >= 2, "ERR: un SWEEP mas");
}

void watchdog() {
    auto *link = new FakeC5;
    link->sweepsMuted = true;  // un barrido que no acaba (bytes perdidos)
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(5630, 5970);
    check(count(link->sent, "SWEEP ") == 1, "watchdog: un SWEEP");
    check(spinUntil([&] { return count(link->sent, "SWEEP ") == 2; }, 5000), "watchdog: sin respuesta, otro SWEEP");
}

void unplugged() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(5630, 5970);
    spinUntil([&] { return seen.updates > 0; }, 3000);
    link->unplug();
    check(seen.lost.contains(QLatin1String("disconnected")), "desenchufada: lost()");
    check(seen.stopped == 1, "desenchufada midiendo: surveyStopped");
    check(!seen.status.open, "desenchufada: estado cerrado");
    const int statuses = seen.statuses;
    b.openDevice();  // se vuelve a enchufar
    check(spinUntil([&] { return seen.opened == 2; }, 3000) && seen.ok && seen.statuses > statuses,
          "vuelta a enchufar: abre otra vez");
}

void closes() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.closeDevice();
    check(!link->isOpen() && !seen.status.open, "cerrar: puerto y estado cerrados");
}

}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    opens();
    noBoard();
    splitReplies();
    noSweepFirmware();
    otherBoard();
    surveys();
    band24();
    errRetries();
    watchdog();
    unplugged();
    closes();
    std::printf(failures ? "\n%d FALLO(S)\n" : "\nTODO OK\n", failures);
    return failures ? 1 : 0;
}
