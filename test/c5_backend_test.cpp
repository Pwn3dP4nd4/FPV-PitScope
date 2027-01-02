// C5Backend (src/c5_backend.h) con un ESP32-C5 falso (FakeC5) que contesta como el firmware ESPsoup: a INFO, CAPS,
// FWOPT? y GAIN, sus lineas; a cada SWEEP, el siguiente barrido de una captura real (test/data/c5_sweep_r1.raw: 5
// barridos 5640..5960 MHz, R1 encendido); a VFM, imagenes PAL sinteticas (test/c5_vfl.h). Mira lo que veria la
// ventana: sus signals y lo que se le manda a la placa.
//   c5_backend_test        todos los casos; sale con 1 si alguno falla
#include <QCoreApplication>
#include <QBuffer>
#include <QElapsedTimer>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>

#include "c5_backend.h"
#include "c5_vfl.h"
#include "h264_decoder.h"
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

// n imagenes NTSC en JPEG, como las del puente ESP32-P4: dos campos de 256 x 240 de un nivel cada una, y uno mas
QByteArray jpegPictures(int n, int level) {
    QImage field(256, 240, QImage::Format_Grayscale8);
    field.fill(level);
    QBuffer jpeg;
    jpeg.open(QIODevice::WriteOnly);
    field.save(&jpeg, "JPG", 90);
    std::string out;
    for (int i = 0; i < 2 * n + 1; ++i) out += vfl::jpegFrame(i, jpeg.data().toStdString(), 240, 256, i % 2 ? 6 : 4);
    return QByteArray::fromStdString(out);
}

// n imagenes NTSC en color, de un color cada una, como las del puente con P4RAW: por parejas de campos de 544 x 240
QByteArray colorPictures(int n, QColor c) {
    QImage field(544, 240, QImage::Format_RGB888);
    field.fill(c);
    QBuffer jpeg;
    jpeg.open(QIODevice::WriteOnly);
    field.save(&jpeg, "JPG", 90);
    std::string out;
    for (int i = 0; i < 2 * n; ++i) out += vfl::jpegFrame(i, jpeg.data().toStdString(), 240, 544, i % 2 ? 14 : 12);
    return QByteArray::fromStdString(out);
}

// Un fichero de test/data en H.264, en sus imagenes: cada una acaba con su trozo de tipo 1 (predicha) o 5 (entera)
std::vector<std::string> h264Pictures(const char *file) {
    std::ifstream f(file, std::ios::binary);
    const std::string raw((std::istreambuf_iterator<char>(f)), {}), mark("\0\0\1", 3);
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t at = raw.find(mark); at != std::string::npos;) {
        const int type = raw[at + 3] & 31;
        const size_t next = raw.find(mark, at + 3);
        const size_t end = next == std::string::npos ? raw.size() : raw[next - 1] ? next : next - 1;  // con 3 ceros o 2
        if (type == 1 || type == 5) out.push_back(raw.substr(from, end - from)), from = end;
        at = next;
    }
    return out;
}

// p4_predicted.h264 (campos de 544 x 240 rojos, verdes y azules, predichos menos el primero), en los dos flujos del
// puente
QByteArray h264Video() {
    std::string out;
    int seq = 0;
    for (const auto &p : h264Pictures(KP_TEST_DATA "/p4_predicted.h264"))
        for (unsigned second : {0u, 2u}) {
            out += vfl::h264Frame(seq, p, 240, 544, 12u + second + (seq < 2 ? 16u : 0u));
            ++seq;
        }
    return QByteArray::fromStdString(out);
}

// Un ESP32-C5 con ESPsoup en el otro lado del cable. Lo que contesta va llegando como por un puerto de verdad: despues,
// en el bucle de eventos, un trozo cada vez. No se puede esperar a que llegue (como en el navegador)
class FakeC5 : public SerialLink {
public:
    bool present = true;  // hay placa
    bool unsupported = false;  // un navegador sin Web Serial
    QByteArray info = "C5SDR 1 ESP32-C5 rev0.1", caps = "CAPS SPEC SWEEP DEMODFM GAIN", fwopt = "FWOPT espsoup-0.3";
    QList<QByteArray> sweeps = recordedSweeps(KP_TEST_DATA "/c5_sweep_r1.raw");
    int errSweeps = 0;        // los primeros SWEEP contestan ERR
    bool splitReplies = false;  // cada respuesta de texto, en dos lecturas
    QList<QByteArray> sent;   // las lineas que le llegaron
    bool sweepsMuted = false;  // los SWEEP no contestan (un barrido que no acaba)
    // un barrido que tarda: el SWEEP no contesta hasta finishSweep(). Como pitscope-c5 0.7.1 (medido el 2026-12-15,
    // a mano por COM10): un STOP a medias contesta "END SWEEP <pasos hechos>" y se pierde lo que llego con el STOP
    // (STOP y SWEEP en el mismo envio: el SWEEP no contesta); lo que llega despues de su respuesta, no
    bool slowSweeps = false;
    int sweepsStarted = 0;    // los SWEEP que la placa empezo (no los perdidos)
    bool sweepRunning() const { return running_; }
    void finishSweep() {  // el que esta en marcha (si se perdio el SWEEP, ninguno)
        if (!std::exchange(running_, false)) return;
        reply(sweeps[next_++ % sweeps.size()]);
    }
    bool mute = false;         // no contesta a nada (otra cosa en el puerto)
    // como el C5 con ESPsoup tras enchufarlo (medido): no contesta hasta reiniciarlo por el USB (resetBoard)
    bool silentUntilReset = false;
    int resets = 0;
    bool known = true;     // ya se abrio alguna vez
    bool asked = false;    // la ultima apertura podia preguntar al usuario (el navegador)
    void setMayAsk(bool on) override { asked = on; }
    int remembered = 0;
    bool gainOk = true;        // GAIN contesta OK
    // a VFM: 3 imagenes PAL blancas, enganchado (st 3: lineas y cuadro)
    QByteArray video = QByteArray::fromStdString(vfl::palPictures(3, 213));
    // tras "VFMZ 1" (firmware pitscope-c5, CAPS VFMZ): las mismas imagenes, comprimidas
    QByteArray zvideo = QByteArray::fromStdString(vfl::zPalPictures(3, 213));

    QByteArray bridge;  // la respuesta a P4? de un puente ESP32-P4 delante del C5 (vacia: no hay puente)
    QByteArray jvideo = jpegPictures(3, 213);
    bool noMemory = false;  // el C5 no puede con 256 px
    QByteArray rawVideo = colorPictures(3, QColor(30, 60, 200));
    bool noRaw = false;  // ni con VFMRAW
    QByteArray hVideo = h264Video();  // lo de VFMRAW tras un P4H264
    bool noH264 = false;  // el puente dice que lo tiene, pero falla

    void open() override {
        QTimer::singleShot(0, this, [this] {  // como en el navegador: despues
            open_ = present && !unsupported;
            emit openFinished(unsupported ? Open::Unsupported : present ? Open::Ok : Open::NotFound);
        });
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
    void resetBoard() override {
        ++resets;
        silentUntilReset = false;
        reply("ESP-ROM:esp32c5-eco2-20250121\nI (200) main_task: Calling app_main()\nC5SDR 6 burst 16380\n");
    }
    bool knownBoard() const override { return known; }
    void rememberBoard() override { ++remembered; }
    void unplug() {
        open_ = present = false;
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
        QTimer::singleShot(0, this, &FakeC5::deliver);  // como un puerto: llega luego, no dentro de write()
    }
    void deliver() {  // un trozo cada vez
        if (pending_.isEmpty() || !open_) return;
        rx_ += pending_.takeFirst();
        if (pending_.isEmpty()) deaf_ = false;  // ya contesto al STOP: lo que llegue ahora, lo atiende
        emit readyRead();
        if (!pending_.isEmpty()) QTimer::singleShot(0, this, &FakeC5::deliver);
    }
    void answer(const QByteArray &line) {
        sent << line;
        if (mute || silentUntilReset || deaf_) return;
        if (line == "STOP" && running_) {  // parado a medias: su final, y sordo hasta haberlo mandado
            running_ = false;
            deaf_ = true;
            return reply("END SWEEP 0 0\n");
        }
        // como ESPsoup 0.7.1 (medido): lo que llega justo despues del STOP que para un VFM se pierde; tras 0,1 s, no
        if (stopped_.isValid() && stopped_.elapsed() < kLostAfterStopMs) return;
        stopped_.invalidate();
        if (line == "STOP" && streaming_) stopped_.start();
        if (line == "STOP") streaming_ = false;
        if (line.startsWith("VFM ")) streaming_ = true;
        if (line == "INFO") reply(info + '\n');
        else if (line == "CAPS") reply(caps + '\n');
        else if (line == "FWOPT?") reply(fwopt + '\n');
        else if (line.startsWith("GAIN ") && gainOk) reply("OK\n");
        else if (line.startsWith("SWEEP ") && errSweeps > 0) --errSweeps, reply("ERR busy\n");
        else if (line.startsWith("SWEEP ") && slowSweeps) ++sweepsStarted, running_ = true;
        else if (line.startsWith("SWEEP ") && !sweepsMuted) ++sweepsStarted, reply(sweeps[next_++ % sweeps.size()]);
        else if (line.startsWith("FREQ ")) reply("OK\n");
        else if (line == "VFMZ 1") compressed_ = true, reply("OK\n");
        else if (line == "VFMZ 0") compressed_ = false, reply("OK\n");
        else if (line == "P4?" && !bridge.isEmpty()) reply(bridge + '\n');
        else if (line.startsWith("P4H264 ") && noH264) reply("ERR p4_memory\n");
        else if (line.startsWith("P4H264 ")) h264_ = true, reply("OK\n");
        else if (line.startsWith("P4JPEG ") || line.startsWith("P4RAW ")) h264_ = false, reply("OK\n");
        else if (line == "VFMRAW") reply(noRaw ? "ERR vfmraw_memory\n" : "OK VFMRAW 2048 24 3\n" + (h264_ ? hVideo
                                                                                                    : rawVideo));
        else if (line.startsWith("VFM 2 2 256 ") && noMemory) reply("ERR vfm_memory 9000\n");
        else if (line.startsWith("VFM 2 2 256 ")) reply("OK VFM 20000000 2 256 0 0 1 0 8192\n" + jvideo);
        else if (line.startsWith("VFM ")) reply("OK VFM 20000000 2 48 0 0 1 900000 8192\n" + (compressed_ ? zvideo : video));
    }

    static constexpr int kLostAfterStopMs = 50;
    QElapsedTimer stopped_;
    bool streaming_ = false;
    bool h264_ = false;  // la ultima orden al puente fue P4H264
    bool running_ = false;  // slowSweeps: un barrido en marcha
    bool deaf_ = false;     // parado a medias: lo que llegue antes de su END SWEEP se pierde
    bool compressed_ = false;  // recibio VFMZ 1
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
    int statuses = 0, updates = 0, stopped = 0, frames = 0;
    SurveyData last;
    QImage frame;
    QVector<Pilot> pilots;
    int pilotLists = 0;

    explicit Seen(C5Backend &b) {
        QObject::connect(&b, &Backend::opened, [this](bool o, const QString &e) { ++opened, ok = o, error = e; });
        QObject::connect(&b, &Backend::message, [this](const QString &m) { message = m; });
        QObject::connect(&b, &Backend::lost, [this](const QString &m) { lost = m; });
        QObject::connect(&b, &Backend::statusChanged, [this](const RadioStatus &s) { status = s, ++statuses; });
        QObject::connect(&b, &Backend::surveyUpdated, [this](const SurveyData &d) { last = d, ++updates; });
        QObject::connect(&b, &Backend::surveyStopped, [this] { ++stopped; });
        QObject::connect(&b, &Backend::frameReady, [this, &b](const QImage &f, qint64) {
            frame = f, ++frames;
            b.frameConsumed();  // como la ventana al pintarla
        });
        QObject::connect(&b, &Backend::pilotsChanged, [this](const QVector<Pilot> &p) { pilots = p, ++pilotLists; });
    }
};

// El bucle de eventos hasta que se cumpla done, como mucho ms
bool spinUntil(const std::function<bool()> &done, int ms) {
    QElapsedTimer t;
    t.start();
    QTimer tick;  // despierta la espera para mirar done y el reloj
    tick.start(5);
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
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
    check(seen.status.open && seen.status.chip == QLatin1String("esp32c5") && seen.status.mode == RadioMode::Idle,
          "apertura: estado abierto, esp32c5, idle");
    check(seen.message.contains(QLatin1String("fake0")) && seen.message.contains(QLatin1String("espsoup-0.3")),
          "apertura: el aviso dice el puerto y el firmware");
    b.openDevice();
    spinUntil([&] { return seen.opened > 1; }, 1000);
    check(seen.opened == 2 && seen.ok && link->sent.size() == 5, "abrir otra vez ya abierta: opened(true) sin ordenes");
}

void opensWithoutWaiting() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    QElapsedTimer t;
    t.start();
    b.openDevice();
    check(t.elapsed() < 100 && seen.opened == 0, "abrir no espera a la placa: vuelve sin opened (la ventana sigue)");
    check(spinUntil([&] { return seen.opened > 0; }, 3000) && seen.ok, "abrir: opened(true) despues");
}

void silentBoard() {
    auto *link = new FakeC5;
    link->mute = true;
    C5Backend b(link);
    Seen seen(b);
    QElapsedTimer t;
    t.start();
    b.openDevice();
    check(t.elapsed() < 100, "placa muda: abrir vuelve enseguida");
    check(spinUntil([&] { return seen.opened > 0; }, 12000) && !seen.ok &&
              seen.error.contains(QLatin1String("compatible firmware")),
          "placa muda: al acabar los plazos, opened(false)");
    check(!link->isOpen(), "placa muda: puerto cerrado");
}

void silentUntilReset() {
    auto *link = new FakeC5;
    link->silentUntilReset = true;
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();
    check(spinUntil([&] { return seen.opened > 0; }, 8000) && seen.ok,
          "muda tras enchufarla: se reinicia por el USB y se abre");
    check(link->resets == 1, "muda tras enchufarla: un reinicio");
    check(count(link->sent, "INFO") == 2 && link->sent.contains("GAIN MANUAL 60"),
          "muda tras enchufarla: INFO otra vez tras el reinicio, y lo demas");

    auto *normal = new FakeC5;
    C5Backend nb(normal);
    Seen ns(nb);
    check(openOk(nb, ns) && normal->resets == 0, "la que contesta no se reinicia");

    auto *dead = new FakeC5;
    dead->mute = true;
    C5Backend db(dead);
    Seen ds(db);
    db.openDevice();
    check(spinUntil([&] { return ds.opened > 0; }, 12000) && !ds.ok && dead->resets == 1,
          "la que no contesta ni tras reiniciarla: un solo reinicio y opened(false)");
}

// Otra cosa con el VID de Espressif (un ESP32 de otro proyecto): al conectar sola no se reinicia
void unknownBoard() {
    auto *link = new FakeC5;
    link->silentUntilReset = true;
    link->known = false;
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();
    check(spinUntil([&] { return seen.opened > 0; }, 8000) && !seen.ok && link->resets == 0 && !link->remembered,
          "placa desconocida y muda: no se reinicia sola");
    check(seen.error.contains(QLatin1String("press Connect")), "placa desconocida y muda: dice como reiniciarla");
    b.setUserAsked(true);  // Conectar
    b.openDevice();
    check(spinUntil([&] { return seen.opened > 1; }, 8000) && seen.ok && link->resets == 1 && link->remembered == 1,
          "placa desconocida y muda, al pulsar Conectar: se reinicia, se abre y queda conocida");
}

void noGainOk() {
    auto *link = new FakeC5;
    link->gainOk = false;  // como antes: se avisa en el log y sigue
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();
    check(spinUntil([&] { return seen.opened > 0; }, 5000) && seen.ok, "GAIN sin OK: abre igual");
}

void unpluggedWhileOpening() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();
    link->unplug();
    check(spinUntil([&] { return seen.opened > 0; }, 3000) && !seen.ok &&
              seen.error.contains(QLatin1String("disconnected")),
          "desenchufada abriendo: opened(false), lo dice");
    spinUntil([] { return false; }, 300);
    check(seen.opened == 1 && !seen.status.open, "desenchufada abriendo: no se abre luego");
}

void surveyWhileOpening() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();
    b.startSurvey(5630, 5970);
    check(seen.stopped == 1, "analizador antes de acabar de abrir: surveyStopped");
    spinUntil([&] { return seen.opened > 0; }, 3000);
    check(seen.ok && count(link->sent, "SWEEP ") == 0, "analizador antes de acabar de abrir: ningun SWEEP en medio");
}

void closeWhileOpening() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();
    b.closeDevice();
    spinUntil([] { return false; }, 300);
    check(seen.opened == 0 && !link->isOpen() && !seen.status.open, "cerrar abriendo: ni se abre ni queda abierta");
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

// Junto al RTL8812BU el C5 es opcional: sin placa enchufada no hay nada que avisar (opened sin texto)
void noBoardOptional() {
    auto *link = new FakeC5;
    link->present = false;
    C5Backend b(link);
    b.setMissing(C5Backend::Missing::Silent);
    Seen seen(b);
    check(!openOk(b, seen) && seen.error.isEmpty(), "opcional, sin placa: opened(false) sin aviso");
    b.setUserAsked(true);  // Conectar los abre todos: el usuario puede querer solo el RTL8812BU
    Seen both(b);
    check(!openOk(b, both) && both.error.isEmpty(), "opcional, sin placa y con Conectar: tampoco");
    b.setMissing(C5Backend::Missing::SayIfAsked);  // la web, con un boton por radio
    Seen own(b);
    check(!openOk(b, own) && own.error.contains(QLatin1String("No ESP32-C5 found")), "web, con su boton: se dice");
    check(link->asked, "web, con su boton: el navegador puede preguntar cual");
    b.setUserAsked(false);
    Seen page(b);
    check(!openOk(b, page) && page.error.isEmpty(), "web, al abrir la pagina: sin aviso");
    check(!link->asked, "web, al abrir la pagina: el navegador no pregunta");
}

// Varias placas: cada C5Backend abre la suya (la ultima que no tenga otro), y sin placa libre, ninguna
void severalBoards() {
    const QStringList ports{QStringLiteral("ttyACM0"), QStringLiteral("ttyACM1")};
    check(freeBoard(ports, {}) == QLatin1String("ttyACM1"), "varias placas: la ultima, como con una");
    check(freeBoard(ports, {QStringLiteral("ttyACM1")}) == QLatin1String("ttyACM0"), "varias placas: la libre");
    check(freeBoard(ports, ports).isEmpty() && freeBoard({}, {}).isEmpty(), "varias placas: sin placa libre, ninguna");
}

void noWebSerial() {
    auto *link = new FakeC5;
    link->unsupported = true;
    C5Backend b(link);
    Seen seen(b);
    check(!openOk(b, seen) && seen.error.contains(QLatin1String("Web Serial")) &&
              seen.error.contains(QLatin1String("Chrome")),
          "navegador sin Web Serial: opened(false), dice que use Chrome o Edge");
    check(link->sent.isEmpty(), "navegador sin Web Serial: no se manda nada");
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
    check(seen.error.contains(QLatin1String("https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/")),
          "firmware sin SWEEP: y donde instalarlo (el instalador de pitscope-c5)");
    check(!link->isOpen(), "firmware sin SWEEP: puerto cerrado");
    check(count(link->sent, "GAIN") == 0, "firmware sin SWEEP: no se toca la ganancia");
}

void otherBoard() {
    auto *link = new FakeC5;
    link->info = "hola";  // no contesta C5SDR
    C5Backend b(link);
    Seen seen(b);
    b.openDevice();  // sin C5SDR: se reinicia una vez (como una muda) y luego se rinde
    check(spinUntil([&] { return seen.opened > 0; }, 12000) && !seen.ok &&
              seen.error.contains(QLatin1String("compatible firmware")),
          "otra placa: opened(false)");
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

// Volver a empezar el barrido a medias (el boton Clear o cambiar de bandas: startSurvey otra vez). Con la placa en
// pleno barrido, el STOP y el SWEEP nuevo salian juntos y el C5 perdia el SWEEP: el analizador se quedaba 3 s parado
// (el watchdog). El SWEEP nuevo tiene que llegarle despues de su respuesta al STOP
void surveyRestart() {
    auto *link = new FakeC5;
    link->slowSweeps = true;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(5630, 5970);
    check(spinUntil([&] { return link->sweepRunning(); }, 1000), "volver a empezar: la placa en pleno barrido");
    b.startSurvey(5630, 5970);
    check(spinUntil([&] { return link->sweepsStarted == 2; }, 1000) && link->sweepRunning(),
          "volver a empezar: la placa empieza el barrido nuevo enseguida (no a los 3 s del watchdog)");
    link->finishSweep();
    const int updates = seen.updates;
    check(spinUntil([&] { return seen.updates > updates; }, 1000), "volver a empezar: llega el espectro nuevo");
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
    link->present = true;  // se vuelve a enchufar
    b.openDevice();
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


// Lo mandado a la placa desde la orden de indice from: la primera linea que empieza por cada prefijo, en orden
bool sentInOrder(const QList<QByteArray> &sent, qsizetype from, const QList<QByteArray> &prefixes) {
    for (const auto &p : prefixes) {
        while (from < sent.size() && !sent[from].startsWith(p)) ++from;
        if (from++ >= sent.size()) return false;
    }
    return true;
}

void watches() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(sentInOrder(link->sent, from, {"FREQ 5656", "VFM 2 2 96 0 0 1 900"}),
          "ver un canal: FREQ 2 MHz por debajo y VFM (nitido, por defecto)");
    check(spinUntil([&] { return seen.frames >= 3; }, 3000), "ver un canal: llegan las imagenes (3)");
    check(seen.frame.size() == QSize(720, 576) && seen.frame.format() == QImage::Format_RGBX8888,
          "las imagenes: 720 x 576 (PAL), RGBX8888 como las del RTL8812BU");
    check(qGray(seen.frame.pixel(360, 288)) == 255, "y lo que manda el C5 (blanco)");
    spinUntil([&] { return seen.status.locked; }, 1000);
    check(seen.status.mode == RadioMode::Watch && seen.status.watchMHz == 5658, "estado: viendo 5658");
    check(seen.status.locked && seen.status.videoStd == QLatin1String("PAL"), "estado: enganchado, PAL");
    check(!seen.status.colour, "estado: sin color, el C5 solo manda el brillo");
    // el desplazamiento, como el off_mhz del RTL8812BU (aviso de sintonia): con tip 0 y blank 1400 kHz sobre el LO
    // (5656), el centro en 5658,45
    check(seen.status.offMHz && std::fabs(*seen.status.offMHz - 0.45) < 0.01,
          "estado: cuanto se aparta el VTX (de tip y blank)");
    // y cuando se leyo, en el reloj monotono: el aviso de sintonia cuenta con el los 5 s seguidos (tuning::Hint). Sin
    // el (0), con el C5 no salia nunca (prueba con un VTX, 20/12/2026)
    const qint64 firstAt = seen.status.atMs;
    const QElapsedTimer waited = [] {
        QElapsedTimer t;
        t.start();
        return t;
    }();
    spinUntil([&] { return seen.status.atMs - firstAt >= 600; }, 1500);
    const qint64 advanced = seen.status.atMs - firstAt;
    check(firstAt > 0 && advanced >= 600 && advanced <= waited.elapsed() + 50,
          "estado: con la hora de lectura, que avanza con el reloj");
    check(count(link->sent, "VFMZ") == 0, "sin VFMZ en CAPS (ESPsoup): no se pide comprimido");
    // fluido: se pide otra vez el video, con 48 px
    const qsizetype before = link->sent.size();
    b.setVideoDetail(VideoDetail::Smooth);
    check(link->sent.back() == "STOP", "viendo, fluido: primero STOP, y lo demas espera a que la placa pare");
    check(spinUntil([&] { return sentInOrder(link->sent, before, {"STOP", "FREQ 5656", "VFM 2 2 48 0 0 1 900"}); },
                    1000),
          "viendo, fluido: VFM con 48 px");
    const int framesBefore = seen.frames;
    check(spinUntil([&] { return seen.frames >= framesBefore + 3; }, 3000),
          "viendo, fluido: siguen llegando imagenes (no se pierde la senal)");
    spinUntil([&] { return seen.status.locked; }, 1000);
    check(seen.status.mode == RadioMode::Watch && seen.status.locked, "viendo, fluido: sigue enganchado");
    b.setVideoDetail(VideoDetail::Sharp);
    b.stop();
    check(link->sent.back() == "STOP", "parar: STOP a la placa");
    const qsizetype idle = link->sent.size();
    b.setVideoDetail(VideoDetail::Smooth);
    check(link->sent.size() == idle, "parado: cambiar la imagen no manda nada");
    b.setVideoDetail(VideoDetail::Sharp);
    check(seen.status.mode == RadioMode::Idle, "parar: estado en reposo");
    const int frames = seen.frames;
    b.watch(5658);
    b.stop();  // antes de que llegue nada: lo que llegue (de antes del STOP) no se muestra
    spinUntil([] { return false; }, 300);
    check(seen.frames == frames, "parado: no llegan mas imagenes");
}

void watchStopsSurvey() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startSurvey(5630, 5970);
    spinUntil([&] { return seen.updates > 0; }, 3000);
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(seen.stopped == 1, "ver un canal midiendo: el analizador se para (surveyStopped)");
    // como tras parar el video: FREQ y VFM esperan a que la placa haya parado el barrido (con el STOP, se perderian)
    check(spinUntil([&] { return sentInOrder(link->sent, from, {"STOP", "FREQ 5656", "VFM "}); }, 1000),
          "y STOP antes de sintonizar");
    check(spinUntil([&] { return seen.frames > 0; }, 3000), "y llega el video");
    const int sweeps = count(link->sent, "SWEEP ");
    spinUntil([] { return false; }, 200);
    check(count(link->sent, "SWEEP ") == sweeps, "y no mas SWEEP");
}

void surveyStopsVideo() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.watch(5658);
    spinUntil([&] { return seen.frames > 0; }, 3000);
    const qsizetype from = link->sent.size();
    b.startSurvey(5630, 5970);
    check(spinUntil([&] { return sentInOrder(link->sent, from, {"STOP", "SWEEP "}); }, 1000),
          "analizador viendo video: STOP y SWEEP");
    check(seen.status.mode == RadioMode::Idle, "analizador viendo video: el video para");
    check(spinUntil([&] { return seen.updates > 0; }, 3000), "analizador viendo video: llega el espectro");
}

void scans() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.startScan();
    check(seen.status.mode == RadioMode::Scan, "escanear: estado scan");
    check(spinUntil([&] { return seen.pilotLists > 0; }, 5000), "escanear: llega la lista de pilotos");
    const bool r1 = seen.pilots.size() == 1 && seen.pilots[0].name == QLatin1String("R1") &&
                    std::fabs(seen.pilots[0].freqMHz - 5658) < 2;
    check(r1, "escanear: R1 en 5658 (el VTX de la captura)");
    check(link->sent.contains("FREQ 5656") || link->sent.contains("FREQ 5657") || link->sent.contains("FREQ 5655"),
          "escanear: se pone a ver el mas fuerte");
    check(spinUntil([&] { return seen.frames > 0; }, 3000) && seen.status.mode == RadioMode::Watch,
          "escanear: y llega su video");
}

// ESPsoup con color (VFMCOLOR): se pide (40 px y 16 U/V por linea) y las imagenes salen en color
void watchesInColor() {
    auto *link = new FakeC5;
    link->caps = "CAPS SPEC SWEEP DEMODFM GAIN VFMCOLOR";
    // el color, entre las lineas (tras la primera imagen, como llega: intercalado con el brillo)
    link->video = QByteArray::fromStdString(vfl::palPictures(1, 139) +
                                            vfl::colorFrame(1, {{100, 0, 0, 40}, {400, 0, 0, 40}}) +
                                            vfl::palPictures(3, 139));
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(sentInOrder(link->sent, from, {"FREQ 5656", "VFM 2 2 96 0 0 1 900 16 0 2"}), "con VFMCOLOR: VFM con color");
    check(spinUntil([&] { return seen.frames >= 4; }, 3000), "con color: llegan las imagenes");
    const QRgb px = seen.frame.pixel(360, 288);
    check(seen.frame.size() == QSize(720, 576) && qRed(px) > qGreen(px) + 60,
          "con color: 720 x 576, y del color que manda el C5 (V > 0: rojo)");
    check(spinUntil([&] { return seen.status.colour; }, 1000), "con color: el estado lo dice (el titulo, sin B/W)");
    // en blanco y negro, aunque la placa tenga color: se pide otra vez el video, sin el color
    const qsizetype before = link->sent.size();
    link->video = QByteArray::fromStdString(vfl::palPictures(4, 139));  // sin pedirlo, la placa no manda color
    b.setColorVideo(false);
    check(spinUntil([&] { return sentInOrder(link->sent, before, {"STOP", "FREQ 5656", "VFM "}); }, 1000) &&
              link->sent.back() == "VFM 2 2 96 0 0 1 900",
          "viendo, en blanco y negro: VFM sin color");
    check(spinUntil([&] { return seen.status.locked && !seen.status.colour; }, 1000), "y el estado, en blanco y negro");
    b.setVideoDetail(VideoDetail::Smooth);
    check(spinUntil([&] { return link->sent.back() == "VFM 2 2 48 0 0 1 900"; }, 1000),
          "en blanco y negro y fluido: 48 px (los 40 son para que quepa el color)");
    b.setColorVideo(true);
    check(spinUntil([&] { return link->sent.back() == "VFM 2 2 40 0 0 1 900 16 0 2"; }, 1000),
          "otra vez en color: VFM con color");
}

// pitscope-c5 (VFMZ): las lineas se piden comprimidas (VFMZ 1 antes del VFM) y se ven igual
void watchesCompressed() {
    auto *link = new FakeC5;
    link->caps = "CAPS SPEC SWEEP DEMODFM GAIN VFMCOLOR VFMZ";
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    check(count(link->sent, "VFMZ") == 0, "VFMZ: nada al abrir (solo al ver)");
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(sentInOrder(link->sent, from, {"FREQ 5656", "VFMZ 1", "VFM 2 2 96 0 0 1 900 16 0 2"}),
          "con VFMZ: VFMZ 1 y luego el VFM de siempre");
    check(spinUntil([&] { return seen.frames >= 3; }, 3000), "con VFMZ: llegan las imagenes (VFZ)");
    check(seen.frame.size() == QSize(720, 576) && qGray(seen.frame.pixel(360, 288)) == 255,
          "con VFMZ: 720 x 576 y lo que manda el C5 (blanco)");
}

// pitscope-c5 con el discriminador del BitScrambler (VFMZ y VFMBS): nitido a 128 px y fluido a 96
void watchesFast() {
    auto *link = new FakeC5;
    link->caps = "CAPS SPEC SWEEP DEMODFM GAIN VFMCOLOR VFMZ VFMBS";
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(sentInOrder(link->sent, from, {"FREQ 5656", "VFMZ 1", "VFM 2 2 128 0 0 1 900 16 0 2"}),
          "con VFMBS: nitido a 128 px");
    b.setVideoDetail(VideoDetail::Smooth);
    check(spinUntil([&] { return link->sent.back() == "VFM 2 2 96 0 0 1 900 16 0 2"; }, 1000),
          "con VFMBS: fluido a 96 px");
}

const char kSdioCaps[] = "CAPS SPEC SWEEP DEMODFM GAIN VFMCOLOR VFMZ VFMBS VFM256";

// La placa con ESP32-P4 (WTDKP4C5-S1): el C5 manda las lineas de 256 px y el P4 las comprime en JPEG (P4JPEG)
void watchesJpeg() {
    auto *link = new FakeC5;
    link->caps = kSdioCaps;
    link->bridge = "P4 0.3.0 usb jtag caps P4JPEG link_khz 40000";
    C5Backend b(link);
    Seen seen(b);
    check(openOk(b, seen) && count(link->sent, "P4?") == 1, "puente P4: se le pregunta al abrir");
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(sentInOrder(link->sent, from, {"FREQ 5656", "VFMZ 0", "P4JPEG 800", "VFM 2 2 256 0 0 1 0 16 0 2"}),
          "puente P4, nitido: 256 px sin comprimir hasta el P4, y JPEG");
    check(spinUntil([&] { return seen.frames >= 3; }, 3000), "puente P4: llegan las imagenes");
    check(seen.frame.size() == QSize(720, 484) && qGray(seen.frame.pixel(360, 240)) >= 250 &&
              qGray(seen.frame.pixel(360, 0)) >= 250,
          "puente P4: 720 x 484 y lo que manda (blanco), tambien arriba del todo");
    check(seen.status.locked && seen.status.videoStd == QLatin1String("NTSC") && seen.status.offMHz.has_value(),
          "puente P4: enganchado, NTSC y cuanto se aparta el VTX");
    b.setVideoDetail(VideoDetail::Smooth);
    check(spinUntil([&] { return link->sent.back() == "VFM 2 2 96 0 0 1 900 16 0 2"; }, 1000) &&
              link->sent.at(link->sent.size() - 2) == "VFMZ 1",
          "puente P4, fluido: como sin puente");
}

void bridgeWithoutJpeg() {
    auto *link = new FakeC5;
    link->caps = kSdioCaps;
    link->bridge = "P4 0.1.1 usb jtag link_khz 40000";
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.watch(5658);
    check(count(link->sent, "P4JPEG") == 0 && link->sent.back() == "VFM 2 2 128 0 0 1 900 16 0 2",
          "un puente sin P4JPEG: el video comprimido por el C5");
}

void jpegThatDoesNotStart() {
    auto *link = new FakeC5;
    link->caps = kSdioCaps;
    link->bridge = "P4 0.3.0 usb jtag caps P4JPEG link_khz 40000";
    link->noMemory = true;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.watch(5658);
    check(spinUntil([&] { return seen.frames >= 3; }, 3000) && link->sent.back() == "VFM 2 2 128 0 0 1 900 16 0 2" &&
              count(link->sent, "VFM 2 2 256") == 1,
          "el C5 no puede con 256 px: se ve comprimido por el C5, sin insistir");
}

const char kRawCaps[] = "CAPS SPEC SWEEP DEMODFM GAIN VFMCOLOR VFMZ VFMBS VFM256 VFMRAW";
const char kRawBridge[] = "P4 0.6.0 usb jtag caps P4JPEG P4RAW link_khz 40000";

// Una camara en blanco y negro en la detallada: el P4 manda sus campos en color, pero grises
void fullDetailOfMonoCamera() {
    auto *link = new FakeC5;
    link->caps = kRawCaps;
    link->bridge = kRawBridge;
    link->rawVideo = colorPictures(3, QColor(90, 90, 90));
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.setVideoDetail(VideoDetail::Full);
    b.watch(5658);
    const bool shown = spinUntil([&] { return seen.frames >= 3 && seen.status.locked; }, 3000);
    check(shown && !seen.status.colour, "detallada, camara en blanco y negro: el estado lo dice");
}

// Detallada, con la placa del ESP32-P4: el C5 le manda la senal casi como llega (VFMRAW) y el P4 la decodifica en color
void watchesFullDetail() {
    auto *link = new FakeC5;
    link->caps = kRawCaps;
    link->bridge = kRawBridge;
    C5Backend b(link);
    Seen seen(b);
    check(openOk(b, seen) && seen.status.fullDetail, "puente con P4RAW: dice que puede con la detallada");
    b.setVideoDetail(VideoDetail::Full);
    const qsizetype from = link->sent.size();
    b.watch(5658);
    check(sentInOrder(link->sent, from, {"FREQ 5656", "P4RAW 850 60 102", "VFMRAW"}) &&
              count(link->sent, "VFM 2 2 256") == 0,
          "detallada: la decodifica el P4");
    check(spinUntil([&] { return seen.frames >= 3; }, 3000), "detallada: llegan las imagenes, una por pareja de campos");
    const QColor c = seen.frame.pixelColor(360, 240);
    check(seen.frame.size() == QSize(720, 484) && c.blue() > 170 && c.red() < 60 && c.green() < 90, "detallada: en color");
    check(seen.status.locked && seen.status.videoStd == QLatin1String("NTSC"), "detallada: enganchado y NTSC");
    check(spinUntil([&] { return seen.status.colour; }, 1000), "detallada: el estado dice que es en color");

    b.setColorVideo(false);
    b.watch(5658);
    const int before = seen.frames;
    check(spinUntil([&] { return seen.frames >= before + 3; }, 3000) && seen.frame.pixelColor(360, 240).saturation() < 10 &&
              link->sent.back() == "VFMRAW",
          "detallada, en blanco y negro: el color lo quita la app");
    check(spinUntil([&] { return seen.status.locked && !seen.status.colour; }, 1000),
          "detallada, en blanco y negro: el estado lo dice");

    const qsizetype back = link->sent.size();
    b.setVideoDetail(VideoDetail::Sharp);
    const QList<QByteArray> sharp{"STOP", "P4RAW 0 0", "VFMZ 0", "P4JPEG 800", "VFM 2 2 256 0 0 1 0"};
    check(spinUntil([&] { return sentInOrder(link->sent, back, sharp); }, 1000),
          "de detallada a nitida: el P4 deja de decodificar, y JPEG de 256 px");
}

const char kH264Bridge[] = "P4 0.7.0 usb jtag caps P4JPEG P4RAW P4H264 link_khz 40000";

// Detallada con un puente que da H.264: en H.264 donde el sistema lo descomprime (Windows); donde no, en JPEG
void watchesH264() {
    // el primero, antes de abrir: Windows lo carga entonces, y en la CI tardo 5 s (openOk espera 3)
    const auto decoder = H264Decoder::create(544, 240);
    auto *link = new FakeC5;
    link->caps = kRawCaps;
    link->bridge = kH264Bridge;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.setVideoDetail(VideoDetail::Full);
    b.watch(5658);
    if (!decoder) {
        check(count(link->sent, "P4H264") == 0 && count(link->sent, "P4RAW 850 60 102") == 1,
              "sin decodificador: en JPEG");
        return;
    }
    check(count(link->sent, "P4H264 400 40 102") == 1 && link->sent.back() == "VFMRAW", "la detallada, en H.264");
    check(spinUntil([&] { return seen.frames >= 6; }, 3000), "H.264: una imagen por pareja de campos, al momento");
    const QColor c = seen.frame.pixelColor(360, 240);
    check(seen.frame.size() == QSize(720, 484) && c.blue() > 240 && c.red() < 15 && c.green() < 15,
          "H.264: la ultima, predicha, con su color");
    check(count(link->sent, "VFMRAW") == 1, "H.264: sin volver a pedirlo");

    // de vuelta tras otra vista: empieza de cero, por las imagenes enteras
    b.setVideoDetail(VideoDetail::Sharp);
    b.setVideoDetail(VideoDetail::Full);
    const int before = seen.frames;
    check(spinUntil([&] { return seen.frames >= before + 6; }, 3000), "H.264: otra vez, tambien");
}

// El H.264 falla (en el puente, o lo que manda no se puede descomprimir): la detallada en JPEG, sin insistir
void h264ThatCannot() {
    if (!H264Decoder::create(544, 240)) return;
    for (const bool garbage : {false, true}) {
        auto *link = new FakeC5;
        link->caps = kRawCaps;
        link->bridge = kH264Bridge;
        link->noH264 = !garbage;
        std::string junk;
        for (int i = 0; i < 80; ++i)
            junk += vfl::h264Frame(i, std::string(200, 'x'), 240, 544, 28u + 2u * unsigned(i % 2));
        if (garbage) link->hVideo = QByteArray::fromStdString(junk);
        C5Backend b(link);
        Seen seen(b);
        openOk(b, seen);
        b.setVideoDetail(VideoDetail::Full);
        b.watch(5658);
        const auto inJpeg = [&] { return seen.frames >= 3 && count(link->sent, "P4RAW 850 60 102") == 1; };
        check(spinUntil(inJpeg, 3000) && count(link->sent, "P4H264") == 1 && seen.status.fullDetail,
              garbage ? "H.264 que no se descomprime: en JPEG" : "el puente no puede con H.264: en JPEG");
    }
}

// Las barras de color que comprimio el ESP32-P4 de verdad (P4BARS 102 h264, 2026-12-31): blanco, amarillo... azul,
// negro
void barsFromTheBoard() {
    const auto d = H264Decoder::create(544, 240);
    if (!d) return;
    const auto pictures = h264Pictures(KP_TEST_DATA "/p4_bars.h264");
    check(pictures.size() == 1, "las barras: una imagen");
    const std::string &p = pictures.at(0);
    std::vector<uint8_t> nv12;
    d->decode({p.begin(), p.end()}, [&](std::vector<uint8_t> out) { nv12 = std::move(out); });
    const auto rgb = c5::nv12ToRgb(nv12, 544, 240);
    check(rgb.size() == 544 * 240 * 3, "las barras del ESP32-P4: se descomprimen, la primera ya sale");
    if (rgb.empty()) return;
    // al 75 %: 191 o 0 de cada color, y de cada uno, en que barras (la primera, blanca, a la derecha)
    constexpr unsigned kOn[3] = {0b00110011, 0b00001111, 0b01010101};
    int worst = 0;
    for (int bar = 0; bar < 8; ++bar)
        for (int c = 0; c < 3; ++c) {
            const int got = rgb[size_t(120 * 544 + bar * 68 + 34) * 3 + size_t(c)], want = kOn[c] >> bar & 1 ? 191 : 0;
            worst = std::max(worst, std::abs(got - want));
        }
    check(worst <= 6, "las barras del ESP32-P4: sus colores (se apartan " + std::to_string(worst) + ")");
}

// Elegida pero la placa no puede: la nitida
void fullDetailThatCannot() {
    auto *old = new FakeC5;
    old->caps = kRawCaps;
    old->bridge = "P4 0.3.0 usb jtag caps P4JPEG link_khz 40000";
    C5Backend b(old);
    Seen seen(b);
    openOk(b, seen);
    b.setVideoDetail(VideoDetail::Full);
    b.watch(5658);
    check(!seen.status.fullDetail && old->sent.back() == "VFM 2 2 256 0 0 1 0 16 0 2", "un puente sin P4RAW: la nitida");

    auto *full = new FakeC5;
    full->caps = kRawCaps;
    full->bridge = kRawBridge;
    full->noRaw = true;
    C5Backend b2(full);
    Seen seen2(b2);
    openOk(b2, seen2);
    b2.setVideoDetail(VideoDetail::Full);
    b2.watch(5658);
    check(spinUntil([&] { return seen2.frames >= 3; }, 3000) && count(full->sent, "VFMRAW") == 1 &&
              !seen2.status.fullDetail,
          "el C5 no puede con VFMRAW: la nitida, sin insistir");
}

// Sin VFMCOLOR, pedir color no cambia nada: el video sigue en blanco y negro, sin volver a pedirlo
void colorWithoutVfmColor() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.setColorVideo(false);
    b.watch(5658);
    const qsizetype from = link->sent.size();
    b.setColorVideo(true);
    check(link->sent.size() == from && link->sent.back() == "VFM 2 2 96 0 0 1 900",
          "firmware sin VFMCOLOR: el color no se pide ni se vuelve a pedir el video");
}

void noVideoFirmware() {
    auto *link = new FakeC5;
    link->caps = "CAPS SPEC SWEEP GAIN";  // sin DEMODFM (ESPsoup antiguo)
    C5Backend b(link);
    Seen seen(b);
    check(openOk(b, seen), "firmware sin DEMODFM: abre (los analizadores funcionan)");
    b.watch(5658);
    check(count(link->sent, "VFM") == 0 && count(link->sent, "FREQ") == 0, "firmware sin DEMODFM: no se pide video");
    check(seen.message.contains(QLatin1String("video")) &&
              seen.message.contains(QLatin1String("https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/")),
          "firmware sin DEMODFM: lo dice, con donde actualizarlo");
}

void unpluggedWatching() {
    auto *link = new FakeC5;
    C5Backend b(link);
    Seen seen(b);
    openOk(b, seen);
    b.watch(5658);
    spinUntil([&] { return seen.frames > 0; }, 3000);
    link->unplug();
    check(seen.lost.contains(QLatin1String("disconnected")) && !seen.status.open,
          "desenchufada viendo video: lost() y estado cerrado");
}

}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    opens();
    opensWithoutWaiting();
    silentBoard();
    silentUntilReset();
    unknownBoard();
    noGainOk();
    unpluggedWhileOpening();
    surveyWhileOpening();
    closeWhileOpening();
    noBoard();
    noBoardOptional();
    severalBoards();
    noWebSerial();
    splitReplies();
    noSweepFirmware();
    otherBoard();
    surveys();
    surveyRestart();
    band24();
    errRetries();
    watchdog();
    unplugged();
    closes();
    watches();
    watchStopsSurvey();
    surveyStopsVideo();
    scans();
    watchesInColor();
    colorWithoutVfmColor();
    watchesFullDetail();
    fullDetailOfMonoCamera();
    watchesH264();
    h264ThatCannot();
    barsFromTheBoard();
    fullDetailThatCannot();
    watchesCompressed();
    watchesFast();
    watchesJpeg();
    bridgeWithoutJpeg();
    jpegThatDoesNotStart();
    noVideoFirmware();
    unpluggedWatching();
    std::printf(failures ? "\n%d FALLO(S)\n" : "\nTODO OK\n", failures);
    return failures ? 1 : 0;
}
