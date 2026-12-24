// Informe HTML de una carrera (src/race_report.cpp) con un historial hecho a mano, sin ventanas ni adaptador:
//   race_report_test        todos los casos; sale con 1 si alguno falla
//   race_report_test --write informe.html     ademas, escribe el informe de prueba (para verlo en el navegador), y
//                                             al lado informe.pdf
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QPalette>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <cstdio>
#include <string>

#include "race_report.h"

using racerec::Ev;

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-72s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

const QDateTime kStart(QDate(2026, 12, 3), QTime(18, 30, 12));

racerec::Event event(double s, Ev kind, int pilot, const QString &channel, const QString &what,
                     const QString &detail = QString(), int sweep = 0) {
    racerec::Event e;
    e.when = kStart.addMSecs(qint64(s * 1000));
    e.raceS = s;
    e.sweep = sweep;
    e.kind = kind;
    e.channel = channel;
    e.what = what;
    e.detail = detail;
    e.race = 1;
    e.pilot = pilot;
    return e;
}

racerec::Pilot pilot(const QStringList &channels, float quality, int seen = 39) {
    racerec::Pilot p;
    p.channels = channels;
    p.health.sweeps = 39;
    p.health.seen = seen;
    p.health.snr_med = 24;
    p.health.snr_low = 23;
    p.health.quality = quality;
    return p;
}

QByteArray jpeg() {
    QImage img(72, 48, QImage::Format_RGB32);
    img.fill(Qt::yellow);
    QByteArray b;
    QBuffer buf(&b);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "JPG");
    return b;
}

racerec::Episode episode(int pilot, int no, double from, double to) {
    racerec::Episode e;
    e.race = 1;
    e.pilot = pilot;
    e.episode = no;
    e.start = kStart.addMSecs(qint64(from * 1000));
    e.startS = from;
    if (to >= 0) {
        e.end = kStart.addMSecs(qint64(to * 1000));
        e.endS = to;
    }
    return e;
}
// los dibujos de la pagina de esta clase ("chart", una grafica; "key", la muestra de una clave)
QStringList drawings(const QString &h, const char *cls) {
    QStringList out;
    const QString open = QStringLiteral("<svg class=\"%1\"").arg(QLatin1String(cls)), close = QStringLiteral("</svg>");
    for (qsizetype i = h.indexOf(open); i >= 0; i = h.indexOf(open, i + 1))
        out << h.mid(i, h.indexOf(close, i) - i);
    return out;
}

// lo que dice la leyenda n de la pagina, clave a clave
QStringList legendOf(const QString &h, int n) {
    const QString open = QStringLiteral("<div class=\"legend\">");
    qsizetype i = -1;
    for (int k = 0; k <= n; k++)
        if ((i = h.indexOf(open, i + 1)) < 0) return {};
    QStringList out;
    const QRegularExpression key(QStringLiteral("</svg>\\s*([^<]+)</"));
    for (auto it = key.globalMatch(h.mid(i, h.indexOf(QStringLiteral("</div>"), i) - i)); it.hasNext();)
        out << it.next().captured(1);
    return out;
}

// una carrera con tres pilotos en el aire y uno que no salio: Ana siempre a 45 dB, Bea a 40 dB y la mitad del tiempo a
// 20, Carlos visto en un solo barrido
racerec::Race groupRace() {
    racerec::Race r;
    r.no = 1;
    r.start = kStart;
    r.end = kStart.addSecs(120);
    r.pilots = {pilot({QStringLiteral("R1")}, 44), pilot({QStringLiteral("R3")}, 12), pilot({QStringLiteral("R6")}, 30, 1),
                pilot({QStringLiteral("R8")}, 0, 0)};
    const char *names[] = {"Ana", "Bea <b>", "Carlos", "Dani"};
    for (int i = 0; i < 4; i++) r.pilots[i].name = QString::fromLatin1(names[i]);
    for (int t = 0; t < 120; t += 4) {
        const auto add = [&](int i, bool seen, float snr) {
            racerec::Sample x;
            x.raceS = t;
            x.seen = x.measured = seen;
            x.snr = seen ? snr : 0;
            r.pilots[i].samples << x;
        };
        add(0, true, 45);
        add(1, true, t < 60 ? 40 : 20);
        add(2, t == 40, 35);
        add(3, false, 0);
    }
    return r;
}

void comparisonCases() {
    const racerec::Race r = groupRace();
    const QVector<racerec::Episode> weak{episode(1, 0, 60, 90)};
    const QString h = racereport::html({r}, {}, weak, 0);
    const QStringList charts = drawings(h, "chart");
    const QString all = charts.value(0);
    check(charts.size() == 4 && h.indexOf(QStringLiteral("SNR of all pilots")) < h.indexOf(QStringLiteral("<summary>")),
          "la de todos: una grafica con todos, antes que la de cada uno");
    const auto colour = [](const QString &svg, int pilot) {
        const QRegularExpression line(
            QStringLiteral("<polyline class=\"snr\"[^>]*stroke=\"(#[0-9a-f]+)\"[^>]*data-pilot=\"%1\"").arg(pilot));
        return line.match(svg).captured(1);
    };
    const QString a = colour(all, 0), b = colour(all, 1), c = colour(all, 2);
    check(!a.isEmpty() && !b.isEmpty() && !c.isEmpty() && a != b && b != c && a != c && colour(all, 3).isEmpty(),
          "la de todos: una linea de cada color, sin el que no se vio");
    QStringList own;
    for (int i = 1; i < charts.size(); i++) own << colour(charts[i], 0) + colour(charts[i], 1) + colour(charts[i], 2);
    own.sort();
    QStringList want{a, b, c};
    want.sort();
    check(own == want, "la de todos: cada piloto, del mismo color en la suya");
    check(legendOf(h, 0) == QStringList({QStringLiteral("Ana · R1"), QStringLiteral("Bea &lt;b&gt; · R3"),
                                         QStringLiteral("Carlos · R6"),
                                         QStringLiteral("weak video below this line (25 dB)")}),
          "la de todos: la leyenda, con sus nombres y canales: " + legendOf(h, 0).join(" / ").toStdString());
    check(legendOf(h, 1) == QStringList({QStringLiteral("SNR at each sweep"),
                                         QStringLiteral("weak video below this line (25 dB)"),
                                         QStringLiteral("weak video")}),
          "leyenda: solo lo que sale en su grafica");
    const QRegularExpression one(QStringLiteral("data-pilot=\"2\"[^>]*points=\"[0-9.]+,[0-9.]+ [0-9.]+,[0-9.]+\""));
    check(one.match(all).hasMatch(), "un piloto medido una sola vez: un punto, no una linea que no se ve");

    const qsizetype from = h.indexOf(QStringLiteral("<table class=\"cmp\""));
    const QStringList rows = h.mid(from, h.indexOf(QStringLiteral("</table>"), from) - from).split(QStringLiteral("<tr>"));
    const auto rowOf = [&](const char *name) { return rows.filter(QString::fromLatin1(name)).value(0); };
    check(rowOf("Ana").contains(QStringLiteral("<td>100 %</td>")) && rowOf("Bea").contains(QStringLiteral("<td>50 %</td>")),
          "tabla: cuanto tiempo llego bien el video de cada uno");
    check(rowOf("Bea").contains(QStringLiteral("<td>1 · 30 s</td>")), "tabla: sus empeoramientos y cuanto duraron");
    check(rowOf("Dani").contains(QStringLiteral("never seen")) &&
              h.contains(QStringLiteral("Not seen in any of the 39 sweeps")),
          "nunca visto: en la tabla y, en su apartado, por que puede ser");
    check(h.contains(QStringLiteral("<div class=\"v\">Carlos (R6), Ana (R1)</div>")),
          "sin problemas: por su nombre, y no quien tuvo un empeoramiento sin foto: " +
              h.mid(h.indexOf(QStringLiteral("No trouble")), 80).toStdString());
    racerec::Race alone = r;
    alone.pilots = {r.pilots[0]};
    check(!racereport::html({alone}, {}, {}, 0).contains(QStringLiteral("class=\"cmp\"")),
          "tabla: con un solo piloto, no sale");

    // en PDF: lo mismo en paginas A4, con las graficas como trazos y las fotos dentro
    const auto count = [](const QByteArray &p, const char *what) { return int(p.count(what)); };
    const QByteArray p1 = racereport::pdf({r}, {}, weak, 0);
    check(p1.startsWith("%PDF-") && p1.trimmed().endsWith("%%EOF"), "PDF: un fichero entero");
    check(count(p1, "/Subtype /Image") == 0, "PDF: las graficas, como trazos (se amplian sin pixeles)");
    // con el PC en tema oscuro, el texto salia blanco sobre el papel
    const auto drawn = [](const QByteArray &p) {  // lo que se pinta, sin las fechas del fichero
        QByteArrayList out;
        for (qsizetype i = p.indexOf("\nstream"); i >= 0; i = p.indexOf("\nstream", i + 1))
            if (const QByteArray x = p.mid(i, p.indexOf("endstream", i) - i); !x.contains("xmpmeta")) out << x;
        return out;
    };
    const QPalette before = QGuiApplication::palette();
    QPalette dark = before;
    dark.setColor(QPalette::Text, Qt::white);
    QGuiApplication::setPalette(dark);
    const QByteArrayList inDark = drawn(racereport::pdf({r}, {}, weak, 0));
    QPalette light = before;
    light.setColor(QPalette::Text, Qt::black);
    QGuiApplication::setPalette(light);
    check(!inDark.isEmpty() && inDark == drawn(racereport::pdf({r}, {}, weak, 0)),
          "PDF: igual con el tema oscuro que con el claro");
    QGuiApplication::setPalette(before);
    racerec::Event shot = event(70, Ev::Shot, 1, QStringLiteral("R3"), QStringLiteral("Weak video: picture"));
    shot.episode = 0;
    shot.jpeg = jpeg();
    check(count(racereport::pdf({r}, {shot}, weak, 0), "/Subtype /Image") == 1, "PDF: con la foto del video flojo");
    racerec::Race second = r;
    second.no = 2;
    const int pages1 = count(p1, "/Type /Page\n"), pages2 = count(racereport::pdf({r, second}, {}, weak, 0), "/Type /Page\n");
    check(pages1 >= 1 && pages2 > pages1, "PDF: cada carrera empieza en su pagina: " + std::to_string(pages1) + " y " +
                                              std::to_string(pages2));
}

// las vueltas de RotorHazard en el apartado de su piloto: Bea va a 40 dB hasta los 60 s y a 20 despues
void lapCases() {
    QLocale::setDefault(QLocale::c());  // los tiempos, con punto
    racerec::Race r = groupRace();
    // salida a los 2 s; vueltas de 30 s, 27 (la mejor), 33 (la del video flojo) y 30, esta con solo 2 medidas
    r.pilots[1].laps = {{0, 2, 2}, {1, 32, 30}, {2, 59, 27}, {3, 92, 33}, {4, 122, 30}};
    for (auto &x : r.pilots[1].samples) x.measured = x.raceS <= 100;
    const QString h = racereport::html({r}, {}, {}, 0);
    const qsizetype from = h.indexOf(QStringLiteral("<table class=\"cmp laps\""));
    const QString table = h.mid(from, h.indexOf(QStringLiteral("</table>"), from) - from);
    const QStringList rows = table.split(QStringLiteral("<tr>"));
    check(h.count(QStringLiteral("<table class=\"cmp laps\"")) == 1 && rows.size() == 7,
          "vueltas: una tabla, solo de quien las tiene, con una fila por paso por meta");
    const auto has = [&](int row, const char *text) { return rows.value(row).contains(QString::fromUtf8(text)); };
    check(has(2, "Start") && has(2, "2.00 s"), "vueltas: el primer paso, la salida");
    check(has(3, "30.00 s") && has(3, "40 / 40 dB") && has(3, "100 %") && !has(3, "class=\"tag"),
          "vueltas: su tiempo, su SNR y su buen video");
    check(has(4, "27.00 s") && has(4, "best lap"), "vueltas: la mejor, marcada (la salida no cuenta)");
    check(has(5, "20 / 20 dB") && has(5, "0 %") && has(5, "worst video"), "vueltas: la de peor video, marcada");
    check(has(6, "few data (2)") && !has(6, "dB"), "vueltas: con pocas medidas, sin nota de video");

    racerec::Race cut = groupRace();
    for (auto &x : cut.pilots[0].samples)
        if (x.raceS > 40 && x.raceS < 80) x.seen = x.measured = false;
    cut.pilots[0].samples[5].intruder = true;  // a los 20 s
    cut.pilots[0].laps = {{1, 34, 34}, {2, 90, 56}};
    const QString hc = racereport::html({cut}, {}, {}, 0);
    check(hc.contains(QStringLiteral("not seen for 40 s")) && hc.count(QStringLiteral("not seen for")) == 1,
          "vueltas: el corte, en la suya");
    check(hc.count(QStringLiteral(">intruder<")) == 1, "vueltas: la que tuvo a otro encima");
    racerec::Race good = groupRace();
    good.pilots[0].laps = {{1, 30, 30}, {2, 60, 30}};
    check(!racereport::html({good}, {}, {}, 0).contains(QStringLiteral("worst video")),
          "vueltas: todas con buen video, ninguna es la peor");
    check(!racereport::html({groupRace()}, {}, {}, 0).contains(QStringLiteral("cmp laps")),
          "vueltas: sin RotorHazard, el informe de siempre");
    check(racereport::pdf({r}, {}, {}, 0).startsWith("%PDF-"), "vueltas: tambien en PDF");
}
}  // namespace

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    // carrera 1: R1 sin problemas, R3 movido a R2 con un video flojo que no se cerro, R6 con un intruso
    racerec::Race race;
    race.no = 1;
    race.start = kStart;
    race.pilots = {pilot({QStringLiteral("R1")}, 21), pilot({QStringLiteral("R3"), QStringLiteral("R2")}, 4),
                   pilot({QStringLiteral("R6")}, 6), pilot({QStringLiteral("R8")}, 0, 0)};
    race.pilots[1].health.lost = 7;  // 7 barridos sin verlo entre la primera y la ultima vez (39 + 7 = 46)
    race.pilots[2].health.drifted = 12;  // R6, a +4,3 MHz de su canal en 12 barridos: el VTX puede estar caliente
    race.pilots[2].health.drift_mhz = 4.3f;
    // la SNR de R3 -> R2 en cada barrido (cada 4 s): 30 dB, un corte de 100 a 120 s, un intruso a los 200
    for (int t = 0; t <= 372; t += 4) {
        racerec::Sample x;
        x.raceS = t;
        x.seen = t < 100 || t > 120;
        x.measured = x.seen;
        x.snr = x.seen ? 30 : 0;
        x.intruder = t == 200;
        race.pilots[1].samples << x;
    }
    QVector<racerec::Event> ev;
    ev << event(0, Ev::Start, -1, QString(), QStringLiteral("Race started"));
    ev << event(1, Ev::Move, 2, QStringLiteral("R6"), QStringLiteral("→ B6 (5828 MHz, +4 dB)"),
                QStringLiteral("Interference <b>here</b>"), 1);
    ev.back().to = QStringLiteral("B6");
    racerec::Event shot = event(198, Ev::Shot, 2, QStringLiteral("R6"), QStringLiteral("Weak video: picture"),
                                QStringLiteral("SNR 23 dB · someone else on its channel"), 21);
    shot.episode = 0;
    shot.jpeg = jpeg();
    ev << shot;
    racerec::Event shot2 = event(80, Ev::Shot, 1, QStringLiteral("R3"), QStringLiteral("Weak video: picture"),
                                 QStringLiteral("SNR 9 dB"), 8);
    shot2.episode = 0;
    shot2.jpeg = jpeg();
    ev << shot2;
    ev << event(150, Ev::Applied, 1, QStringLiteral("R3"), QStringLiteral("Moved to R2 (5695 MHz)"));
    racerec::Event lost = event(124, Ev::Lost, 1, QStringLiteral("R3"), QStringLiteral("Not seen for 0:28"));
    lost.fromS = 96;  // el de sus muestras: desde su ultima SNR medida hasta que se le vuelve a ver
    ev << lost;
    ev << event(110, Ev::Info, -1, QString(), QStringLiteral("Checkpoint"));  // en medio del corte
    for (int i = 0; i < 4; i++) ev << event(372, Ev::Summary, i, QString(), QStringLiteral("Summary"), {}, 39);
    const QVector<racerec::Episode> eps{episode(2, 0, 2, 340), episode(1, 0, 65, -1)};

    const QString h = racereport::html({race}, ev, eps, 0);
    if (argc > 2 && QString::fromLocal8Bit(argv[1]) == QLatin1String("--write")) {
        QFile f(QString::fromLocal8Bit(argv[2]));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(h.toUtf8());
        QFile p(QString::fromLocal8Bit(argv[2]).replace(QStringLiteral(".html"), QStringLiteral(".pdf")));
        if (p.open(QIODevice::WriteOnly | QIODevice::Truncate)) p.write(racereport::pdf({race}, ev, eps, 0));
    }
    std::printf("  %d caracteres\n", int(h.size()));
    {
        const QString termo = QStringLiteral("\U0001F321");
        const qsizetype r6 = h.indexOf(QStringLiteral("<summary>Pilot 3 · R6"));
        const QString sec = h.mid(r6, h.indexOf(QStringLiteral("<summary>"), r6 + 1) - r6);
        const bool mhz = sec.contains(QStringLiteral("+4.3 MHz")) || sec.contains(QStringLiteral("+4,3 MHz"));
        check(r6 >= 0 && sec.contains(termo) && mhz &&
                  sec.contains(QStringLiteral("12 of 39")) && sec.contains(QStringLiteral("overheating")),
              "desvio: R6, con el termometro, cuanto, en cuantos barridos y por que");
        check(h.count(QStringLiteral("overheating")) == 1, "desvio: solo en el piloto desviado");
    }
    check(h.startsWith(QStringLiteral("<!DOCTYPE html>")) && h.contains(QStringLiteral("<meta charset=\"utf-8\">")),
          "una pagina HTML entera, en UTF-8");
    check(h.contains(QStringLiteral("18:30:12 – 18:36:24")) && h.contains(QStringLiteral("6 min 12 s")),
          "la carrera: de que hora a que hora y cuanto duro");
    check(h.contains(QStringLiteral("18:30:14 – 18:35:52")) && h.contains(QStringLiteral("5 min 38 s")) &&
              h.contains(QStringLiteral("+0:02")) && h.contains(QStringLiteral("+5:40")),
          "un empeoramiento: hora de principio y fin, duracion y tiempo desde la salida");
    check(h.contains(QStringLiteral("18:33:30")) && h.contains(QStringLiteral("+3:18")) &&
              h.contains(QStringLiteral("sweep 21")),
          "su peor momento: hora, tiempo desde la salida y barrido");
    check(h.contains(QStringLiteral("18:31:17 – until the end")), "un empeoramiento sin cerrar: hasta el final");
    check(h.contains(QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(jpeg().toBase64())),
          "la imagen, dentro de la pagina");
    check(h.count(QStringLiteral("data:image/jpeg;base64,")) == 2, "una imagen por empeoramiento");
    check(h.count(QStringLiteral("<img class=\"zoom\"")) == 2 && h.contains(QStringLiteral("id=\"zoomed\"")) &&
              h.count(QStringLiteral("data:image/jpeg;base64,")) == 2,
          "las imagenes se amplian con un clic (la misma, sin repetirla en la pagina)");
    check(h.contains(QStringLiteral("not what the pilot saw")), "la aclaracion: no es lo que vio el piloto");
    {
        // con las imagenes ya guardadas aparte (los datos, con su carpeta): enlazadas, no dentro otra vez
        const QString linked = racereport::html({race}, ev, eps, 0, [](const racerec::Event &e) {
            return QStringLiteral("fotos/p%1-%2.jpg").arg(e.pilot + 1).arg(e.episode + 1);
        });
        check(!linked.contains(QStringLiteral("data:image/jpeg")) &&
                  linked.contains(QStringLiteral("<img class=\"zoom\" src=\"fotos/p2-1.jpg\"")) &&
                  linked.contains(QStringLiteral("src=\"fotos/p3-1.jpg\"")),
              "imagenes ya guardadas aparte: el informe las enlaza, sin llevarlas dentro");
    }
    const int r6 = h.indexOf(QStringLiteral("<summary>Pilot 3 · R6")), r1 = h.indexOf(QStringLiteral("<summary>Pilot 1 · R1"));
    check(r6 >= 0 && r1 > r6, "primero los pilotos con problemas");
    check(h.lastIndexOf(QStringLiteral("<details"), r6) == h.lastIndexOf(QStringLiteral("<details open"), r6) &&
              h.lastIndexOf(QStringLiteral("<details open"), r1) < h.lastIndexOf(QStringLiteral("<details"), r1),
          "con problemas, abierto; sin problemas, cerrado");
    check(h.contains(QStringLiteral("Pilot 2 · R3 → R2")), "los canales por los que ha pasado");
    check(h.contains(QStringLiteral("never seen")), "un piloto que no se ha visto nunca lo dice");
    check(h.contains(QStringLiteral("Interference &lt;b&gt;here&lt;/b&gt;")) &&
              !h.contains(QStringLiteral("<b>here</b>")),
          "los textos del historial, escapados");
    check(h.contains(QStringLiteral("Timeline")), "la cronologia completa, al final");
    {
        // los cambios de canal son para la carrera siguiente: se deciden al parar (uno por piloto, Ev::Move) y se
        // aplican con la carrera parada (Ev::Applied). Medido: el 5-12, en plena carrera, "Cambios de canal 0" con
        // recomendaciones que iban y venian
        QVector<racerec::Event> e4 = ev;
        e4 << event(372, Ev::Move, 1, QStringLiteral("R2"), QStringLiteral("For the next race: → R5"));
        e4.back().to = QStringLiteral("R5");
        e4 << event(380, Ev::Applied, 1, QStringLiteral("R2"), QStringLiteral("Moved to R5"));
        e4.back().to = QStringLiteral("R5");
        const QString o = racereport::html({race}, e4, eps, 0);
        check(o.contains(QStringLiteral("For the next race: move to B6.")), "siguiente carrera: a donde cambiarlo");
        check(o.contains(QStringLiteral("For the next race: move to R5. Applied.")),
              "siguiente carrera: si se aplico, lo dice");
        check(o.contains(QStringLiteral("<div class=\"l\">For the next race</div><div class=\"v\">R2 → R5, R6 → B6")),
              "siguiente carrera: en la tarjeta, los cambios");
        check(racereport::html({race}, {}, eps, 0)
                  .contains(QStringLiteral("<div class=\"l\">For the next race</div><div class=\"v\">–")),
              "siguiente carrera: sin cambios, la tarjeta lo dice");
        // se aplica con la carrera ya parada (Race::end): no la alarga, ni dice que siguio sin nadie
        racerec::Race ended = race;
        ended.end = kStart.addSecs(372);
        QVector<racerec::Event> late = e4;
        late << event(372 + 600, Ev::Applied, 2, QStringLiteral("R6"), QStringLiteral("Moved to B6"));
        late.back().to = QStringLiteral("B6");
        const QString o2 = racereport::html({ended}, late, eps, 0);
        check(o2.contains(QStringLiteral("18:30:12 – 18:36:24 (6 min 12 s)")) &&
                  !o2.contains(QStringLiteral("no pilot seen after")) &&
                  o2.contains(QStringLiteral("For the next race: move to B6. Applied.")),
              "siguiente carrera: aplicar despues de parar no alarga la carrera");
    }
    {
        // un "OK" sin problema antes no dice nada (medido: el 5-12, uno por piloto a los +0:38); el que llega tras un
        // problema si (se ha recuperado). El resumen final de un piloto es la linea de arriba: en su lista, no
        QVector<racerec::Event> e3 = ev;
        e3 << event(38, Ev::Ok, 0, QStringLiteral("R1"), QStringLiteral("First OK"));
        e3 << event(300, Ev::Ok, 2, QStringLiteral("R6"), QStringLiteral("Back to OK"));
        const QString o = racereport::html({race}, e3, eps, 0);
        check(!o.contains(QStringLiteral("First OK")) && o.count(QStringLiteral("Back to OK")) == 2,
              "OK: sin problema antes, fuera; tras uno, en su piloto y en la cronologia");
        const int r6 = o.indexOf(QStringLiteral("<summary>Pilot 3 · R6"));
        const QString sec = o.mid(r6, o.indexOf(QStringLiteral("<summary>Pilot"), r6 + 10) - r6);
        check(r6 > 0 && !sec.contains(QStringLiteral(">Summary<")) && !sec.contains(QStringLiteral("> · Summary")) &&
                  !sec.contains(QStringLiteral("Summary</td>")) &&
                  o.mid(o.indexOf(QStringLiteral("Timeline"))).contains(QStringLiteral("Pilot 3 · R6</b> · Summary")),
              "resumen: no en la lista de su piloto (es la linea de arriba), si en la cronologia");
    }
    {
        // las estadisticas del momento de cada evento: no en la fila (las de su piloto ya van arriba; medido: cada
        // evento del informe repetia la linea entera), sino en su ayuda
        QVector<racerec::Event> e2 = ev;
        racerec::Event warn = event(90, Ev::Warn, 0, QStringLiteral("R1"),
                                    QStringLiteral("Weak video: not the channel"), QStringLiteral("Check its antennas."));
        warn.stats = QStringLiteral("SNR 32 / 24 dB, quality 24 dB.");
        e2 << warn;
        const QString o = racereport::html({race}, e2, eps, 0);
        check(o.contains(QStringLiteral("Weak video: not the channel · Check its antennas.</td>")) &&
                  o.contains(QStringLiteral("title=\"SNR 32 / 24 dB, quality 24 dB.\"")) &&
                  !o.contains(QStringLiteral("· SNR 32 / 24 dB")),
              "eventos: las estadisticas del momento, en su ayuda y no en la fila");
    }
    // medido: el 5-12 hubo dos "Carrera 1" a "7" (el numero vuelve a 1 con cada ventana o al abrir la app)
    check(h.contains(QStringLiteral("<h1>Race 1 · 18:30 · ")), "el titulo de la carrera, con su numero y su hora");
    check(racereport::html({race}, ev, eps, 1).contains(QStringLiteral("<title>Race 1 · 18:30 · Race report")) &&
              h.contains(QStringLiteral("<title>Race report")),
          "el titulo de la pagina de una carrera, con su numero y su hora (varias abiertas en el navegador)");
    const QStringList charts = drawings(h, "chart");
    const QString own = charts.value(0);
    check(charts.size() == 1, "grafica de SNR: solo de los pilotos con SNR medida");
    check(own.count(QStringLiteral("<polyline class=\"snr\"")) == 2, "grafica de SNR: un corte parte la linea");
    check(own.count(QStringLiteral("class=\"gap\"")) == 1, "grafica de SNR: el corte, sombreado");
    check(own.count(QStringLiteral("class=\"intr\"")) == 1, "grafica de SNR: el intruso, marcado");
    check(own.count(QStringLiteral("class=\"weak\"")) == 1, "grafica de SNR: su empeoramiento, sombreado");
    check(own.contains(QStringLiteral(">SNR (dB)<")) && own.contains(QStringLiteral(">time from the start<")),
          "grafica de SNR: que mide cada eje");
    check(legendOf(h, 0) == QStringList({QStringLiteral("SNR at each sweep"),
                                         QStringLiteral("weak video below this line (25 dB)"),
                                         QStringLiteral("weak video"), QStringLiteral("pilot not seen"),
                                         QStringLiteral("someone else on its channel")}),
          "grafica de SNR: su leyenda, con el umbral de video flojo: " + legendOf(h, 0).join(" / ").toStdString());
    check(!h.contains(QStringLiteral("SNR of all pilots")), "la de todos: con un solo piloto medido, no sale");
    comparisonCases();
    lapCases();
    // el corte de 100 a 120 s: desde la ultima SNR medida (96 s) hasta que se le vuelve a ver (124 s)
    check(h.contains(QStringLiteral("Pilot not seen: 1 time(s), 28 s in total")),
          "cortes: cuantos y cuanto en total, en su piloto");
    check(h.contains(QStringLiteral("18:31:48 – 18:32:16")) && h.contains(QStringLiteral("+1:36 to +2:04")),
          "cortes: de que hora a que hora y desde la salida");
    check(h.contains(QStringLiteral("1 dropout(s)")) && !h.contains(QStringLiteral("1 warning(s)")),
          "cortes: en las etiquetas del piloto, no ademas como aviso");
    check(h.count(QStringLiteral("Not seen for 0:28")) == 1, "cortes: su evento, solo en la cronologia (no repetido)");
    {
        // en la cronologia, a la hora en que se le dejo de ver (no a la que se le volvio a ver) y hasta cuando
        const int tl = h.indexOf(QStringLiteral("Timeline"));
        const int row = h.indexOf(QStringLiteral("Not seen for 0:28"), tl);
        const int mid = h.indexOf(QStringLiteral("Checkpoint"), tl);
        const int tr = h.lastIndexOf(QStringLiteral("<tr>"), row);
        const QString cell = h.mid(tr, row - tr);
        check(row > 0 && mid > row && cell.contains(QStringLiteral("18:31:48")) &&
                  cell.contains(QStringLiteral("+1:36")),
              "cortes: en la cronologia, a la hora en que se le dejo de ver");
        check(h.mid(row, 200).contains(QStringLiteral("until 18:32:16")), "cortes: en la cronologia, hasta cuando");
    }
    {
        // un video flojo, igual: a la hora en que empezo su empeoramiento (no la de su peor momento, la de la imagen),
        // hasta cuando y su peor momento. R6: de 2 s a 340 s, peor a los 198 s; R3: desde los 65 s, sin acabar
        const QString tl = h.mid(h.indexOf(QStringLiteral("Timeline")));
        const int r6 = tl.indexOf(QStringLiteral("Pilot 3 · R6</b> · Weak video: picture"));
        const int moved = tl.indexOf(QStringLiteral("Moved to R2"));
        const int tr = tl.lastIndexOf(QStringLiteral("<tr>"), r6);
        check(r6 > 0 && moved > r6 && tl.mid(tr, r6 - tr).contains(QStringLiteral("18:30:14")) &&
                  tl.mid(tr, r6 - tr).contains(QStringLiteral("+0:02")),
              "video flojo: en la cronologia, a la hora en que empezo");
        check(tl.mid(r6, 300).contains(QStringLiteral("until 18:35:52 (5 min 38 s) · worst moment 18:33:30")),
              "video flojo: en la cronologia, hasta cuando y su peor momento");
        const int r3 = tl.indexOf(QStringLiteral("Pilot 2 · R3 → R2</b> · Weak video: picture"));
        check(r3 > 0 && tl.mid(r3, 300).contains(QStringLiteral("until the end · worst moment 18:31:32")),
              "video flojo: en la cronologia, el que no se recupero, hasta el final");
    }
    // de cuantos: los barridos entre la primera y la ultima vez que se le vio (como ChannelHealth::lost); medido: el
    // 5-12, "185 corte(s)" sin saber de cuantos (eran 185 de 342)
    check(h.contains(QStringLiteral(" · 7 of 46 sweeps without it (15 %) · ")) &&
              h.contains(QStringLiteral(" · 0 of 39 sweeps without it (0 %) · ")) &&
              !h.contains(QStringLiteral("dropout(s) · ")),
          "cortes: las estadisticas, cuantos barridos sin verlo de cuantos y en porcentaje");
    const QString none = racereport::html({race}, ev, eps, 2);
    check(!none.contains(QStringLiteral("Race 1")), "solo la carrera pedida (la 2 no existe)");

    {
        // medido (carrera del 5-12, 11:44): R1 con 3 imagenes y 2 avisos (calidad 25 dB) salia antes que R6, con un
        // solo grave pero calidad 4 dB y 60 cortes. Manda como se vio, no cuantos eventos hubo
        racerec::Race r;
        r.no = 1;
        r.start = kStart;
        r.pilots = {pilot({QStringLiteral("R1")}, 25), pilot({QStringLiteral("R6")}, 4)};
        QVector<racerec::Event> e;
        for (int k = 0; k < 3; k++) e << event(10 + k, Ev::Shot, 0, QStringLiteral("R1"), QStringLiteral("Weak"));
        for (int k = 0; k < 2; k++) e << event(20 + k, Ev::Warn, 0, QStringLiteral("R1"), QStringLiteral("Weak"));
        e << event(30, Ev::Problem, 1, QStringLiteral("R6"), QStringLiteral("Channel problem"));
        const QString o = racereport::html({r}, e, {}, 0);
        const int bad = o.indexOf(QStringLiteral("Pilot 2 · R6")), fair = o.indexOf(QStringLiteral("Pilot 1 · R1"));
        check(bad >= 0 && fair > bad, "con problemas, primero el que peor se vio (calidad), no el de mas eventos");
        check(o.contains(QStringLiteral("<div class=\"l\">Worst video</div>"
                                        "<div class=\"v\">Pilot 2 (R6) · 4 dB</div>")),
              "peor video: el que peor se vio, con su calidad");
        r.pilots[1].name = QStringLiteral("Bea");  // de una manga guardada (src/heats.h): su nombre, no su numero
        const QString named = racereport::html({r}, e, {}, 0);
        check(named.contains(QStringLiteral("Bea · R6")) && !named.contains(QStringLiteral("Pilot 2")) &&
                  named.contains(QStringLiteral("<div class=\"v\">Bea (R6) · 4 dB</div>")),
              "con nombre: el piloto por su nombre, tambien en el peor video");
        r.pilots = {pilot({QStringLiteral("R1")}, 33), pilot({QStringLiteral("R6")}, 22)};
        const QString fine = racereport::html({r}, {}, {}, 0);
        check(fine.contains(QStringLiteral("<div class=\"l\">Worst video</div><div class=\"v\">–</div>")) &&
                  fine.contains(QStringLiteral("<div class=\"v\">R6, R1</div>")),
              "peor video: si nadie ha tenido problemas, nadie (medido: R6 era a la vez el peor y sin problemas)");
    }
    {
        // no son cortes: antes de salir, despues de aterrizar ni mientras cambia de canal (Aplicar: el monitor
        // vuelve a empezar con el canal nuevo)
        racerec::Race r;
        r.no = 1;
        r.start = kStart;
        r.pilots = {pilot({QStringLiteral("R1"), QStringLiteral("R2")}, 30)};
        for (int t = 0; t <= 200; t += 4) {
            racerec::Sample x;
            x.raceS = t;
            x.seen = (t >= 20 && t <= 40) || (t >= 84 && t <= 160);
            x.measured = x.seen;
            x.snr = 30;
            r.pilots[0].samples << x;
        }
        const QString o = racereport::html(
            {r}, {event(60, Ev::Applied, 0, QStringLiteral("R1"), QStringLiteral("Moved to R2"))}, {}, 0);
        check(!o.contains(QStringLiteral("Pilot not seen")) && !o.contains(QStringLiteral("class=\"gap\"")),
              "cortes: ni antes de salir, ni tras aterrizar, ni al cambiar de canal");
    }
    {
        // medido (5-12, 13:52:30): parada al empezar, 0 barridos; salia "sin problemas" con los cuatro pilotos
        racerec::Race r;
        r.no = 1;
        r.start = kStart;
        r.pilots = {pilot({QStringLiteral("R1")}, 0, 0), pilot({QStringLiteral("R8")}, 0, 0)};
        for (auto &p : r.pilots) p.health.sweeps = 0;
        const QString o = racereport::html({r}, {event(0, Ev::Start, -1, QString(), QStringLiteral("Race started"))},
                                           {}, 0);
        check(!o.contains(QStringLiteral("no trouble")) && o.count(QStringLiteral(">no data</span>")) == 2,
              "sin barridos: sin datos, no sin problemas");
        check(o.contains(QStringLiteral("<div class=\"l\">No trouble</div><div class=\"v\">–</div>")),
              "sin barridos: nadie en la tarjeta de sin problemas");
    }

    {
        // resumen del dia por canal (informe de todas las carreras). Medido el 5-12: R6 con problemas en casi todas,
        // R8 sin ver en varias; eso no se veia sin abrir carrera por carrera
        const auto ch = [](const char *name, double mhz, float q, int seen = 39) {
            racerec::Pilot p = pilot({QString::fromLatin1(name)}, q, seen);
            p.health.ch.name = name;
            p.health.ch.mhz = mhz;
            return p;
        };
        QVector<racerec::Race> day(4);
        for (int i = 0; i < 4; i++) {
            day[i].no = i + 1;
            day[i].start = kStart.addSecs(600 * i);
        }
        day[0].pilots = {ch("R8", 5917, 30), ch("R6", 5843, 12), ch("R1", 5658, 33)};
        day[1].pilots = {ch("R8", 5917, 0, 0), ch("R6", 5843, 31), ch("R1", 5658, 32)};
        day[2].pilots = {ch("R8", 5917, 0, 0), ch("R6", 5843, 0, 0)};  // nadie en el aire: no cuenta
        day[3].pilots = {ch("R8", 5917, 29), ch("R6", 5843, 9), ch("R2", 5695, 30)};
        day[3].pilots[2].channels = {QStringLiteral("R1"), QStringLiteral("R2")};  // R1 movido a R2
        QVector<racerec::Event> e;
        // los problemas, del canal en que estaba (Event::channel)
        const auto at = [&](int race, Ev kind, int pilot, const char *channel) {
            racerec::Event x = event(60, kind, pilot, QString::fromLatin1(channel), QStringLiteral("x"));
            x.race = race;
            e << x;
        };
        at(1, Ev::Problem, 1, "R6");
        at(4, Ev::Problem, 1, "R6");
        at(4, Ev::Applied, 2, "R1");
        const QString all = racereport::html(day, e, {}, 0);
        const int sum = all.indexOf(QStringLiteral("Summary by channel")), first = all.indexOf(QStringLiteral("<h1>"));
        check(sum >= 0 && sum < first, "dia: el resumen por canal, arriba del todo");
        check(!racereport::html(day, e, {}, 4).contains(QStringLiteral("Summary by channel")),
              "dia: no en el informe de una sola carrera");
        const int r1 = all.indexOf(QStringLiteral("<th>R1</th>")), r2 = all.indexOf(QStringLiteral("<th>R2</th>")),
                  r6 = all.indexOf(QStringLiteral("<th>R6</th>")), r8 = all.indexOf(QStringLiteral("<th>R8</th>"));
        check(r1 > sum && r2 > r1 && r6 > r2 && r8 > r6, "dia: un canal por fila, por frecuencia");
        check(all.count(QStringLiteral("<th class=\"race\">")) == 3, "dia: una columna por carrera con alguien visto");
        const QString row6 = all.mid(r6, r8 - r6);
        check(row6.contains(QStringLiteral(">12 dB<")) && row6.contains(QStringLiteral(">31 dB<")) &&
                  row6.contains(QStringLiteral(">9 dB<")) && row6.contains(QStringLiteral("2 of 3")),
              "dia: R6, su calidad en cada carrera y en cuantas tuvo problemas");
        check(all.mid(r8, 2000).contains(QStringLiteral("never seen")), "dia: R8 sin ver en una");
        check(all.mid(r1, r2 - r1).contains(QStringLiteral("→ R2")), "dia: R1 movido a R2 en la ultima");
    }

    {
        // Guardar y recuperar todo lo apuntado (la version web, al recargar): lo mismo en el informe
        racerec::Session s{ev, {race}, eps};
        s.races[0].pilots[0].health.ch = advisor::Candidate{"R1", 5658, false, 0};
        s.races[0].pilots[0].name = QStringLiteral("Ana");
        s.races[0].pilots[0].pilotId = QStringLiteral("id-ana");
        s.events[2].thumb = QImage::fromData(jpeg()).scaled(36, 24);
        const QByteArray packed = racerec::pack(s);
        const std::optional<racerec::Session> back = racerec::unpack(packed);
        check(back.has_value(), "guardado: se recupera");
        if (back) {
            check(racereport::html(back->races, back->events, back->episodes, 0) ==
                      racereport::html(s.races, s.events, s.episodes, 0),
                  "guardado: el mismo informe");
            check(back->races[0].pilots[0].health.ch.name == "R1" && back->races[0].pilots[0].health.ch.mhz == 5658 &&
                      back->races[0].pilots[1].samples.size() == race.pilots[1].samples.size() &&
                      back->events[2].thumb.size() == QSize(36, 24) && back->events[5].fromS == 96 &&
                      !back->episodes[1].end.isValid(),
                  "guardado: canal, barridos, miniatura, corte y empeoramiento sin cerrar");
            check(back->races[0].pilots[0].name == QStringLiteral("Ana") &&
                      back->races[0].pilots[0].pilotId == QStringLiteral("id-ana") && back->races[0].pilots[1].name.isEmpty(),
                  "guardado: el nombre y el id de su piloto");
            check(racerec::pack(*back) == packed, "guardado: todo igual (se guarda otra vez igual)");
        }
        check(!racerec::unpack(QByteArray()).has_value() && !racerec::unpack("no es esto").has_value(),
              "guardado: nada, o otra cosa, no se recupera");
        check(!racerec::unpack(packed.left(packed.size() / 2)).has_value(), "guardado: cortado, no se recupera");
        racerec::Session odd = s;
        odd.events[0].kind = static_cast<racerec::Ev>(99);
        check(!racerec::unpack(racerec::pack(odd)).has_value(), "guardado: con un aviso que no existe, no se recupera");
    }

    {
        // los informes guardados, para abrirlos desde la app: el nombre del autoguardado, en un solo sitio
        racerec::Race r;
        r.no = 2;
        r.start = kStart;
        check(racereport::autosaveName(r) == QStringLiteral("carrera-20261203-183012-2"),
              "guardados: el nombre del autoguardado, cuando empezo y su numero");
        QTemporaryDir dir, other;
        const auto write = [](const QString &fn, int minutesAgo) {
            QFile f(fn);
            if (!f.open(QIODevice::WriteOnly)) return;
            f.write("<html></html>");
            f.flush();  // si no, en Linux se escribe al cerrar y la fecha vuelve a ser la de ahora (medido: en la CI)
            f.setFileTime(QDateTime::currentDateTime().addSecs(-60 * minutesAgo), QFileDevice::FileModificationTime);
        };
        const QString oldest = QDir(dir.path()).filePath(QStringLiteral("carrera-1.html"));
        const QString newest = QDir(dir.path()).filePath(QStringLiteral("carrera-2.html"));
        const QString manual = QDir(other.path()).filePath(QStringLiteral("mio.html"));
        write(oldest, 30);
        write(newest, 1);
        write(manual, 10);
        write(QDir(dir.path()).filePath(QStringLiteral("carrera-2.csv")), 0);  // los datos no son un informe
        const QString gone = QDir(other.path()).filePath(QStringLiteral("borrado.html"));
        const QStringList got = racereport::savedReports(dir.path(), {manual, gone, oldest}, 10);
        for (const QString &g : got) std::printf("    %s\n", qUtf8Printable(QFileInfo(g).fileName()));
        check(got.size() == 3 && QFileInfo(got.value(0)) == QFileInfo(newest) &&
                  QFileInfo(got.value(1)) == QFileInfo(manual) && QFileInfo(got.value(2)) == QFileInfo(oldest),
              "guardados: los de la carpeta y los guardados a mano, del mas reciente, sin repetir ni borrados");
        check(racereport::savedReports(dir.path(), {manual}, 2).size() == 2, "guardados: como mucho los pedidos");
        check(racereport::savedReports(QDir(dir.path()).filePath(QStringLiteral("no-existe")), {}, 10).isEmpty(),
              "guardados: sin carpeta ni guardados a mano, ninguno");
    }

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
