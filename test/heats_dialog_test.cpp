// Ventana de pilotos y mangas (src/heats_dialog.h), por sus controles, sin pantalla. Sin adaptador.
//   heats_dialog_test       sale con 1 si algun caso falla
#include <QApplication>
#include <QComboBox>
#include <QFont>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

#include <algorithm>
#include <cstdio>
#include <string>

#include "analyzer_style.h"
#include "fake_rotorhazard.h"
#include "heats_dialog.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what, const QString &seen = QString()) {
    std::printf("%-66s %s", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok && !seen.isEmpty()) std::printf("  (%s)", qUtf8Printable(seen));
    std::printf("\n");
    if (!ok) failures++;
}

template <class T>
T *find(const QWidget &w, const char *name) {
    T *c = w.findChild<T *>(QString::fromLatin1(name));
    if (!c) {
        std::fprintf(stderr, "heats_dialog_test: no hay %s\n", name);
        std::abort();
    }
    return c;
}

QStringList texts(const QListWidget *l) {
    QStringList out;
    for (int i = 0; i < l->count(); i++) out << l->item(i)->text();
    return out;
}

// La manga a la vista, fila a fila: "piloto canal"
QStringList lineup(const HeatsDialog &d) {
    const auto *t = find<QTableWidget>(d, "lineup");
    QStringList out;
    for (int r = 0; r < t->rowCount(); r++)
        out << static_cast<QComboBox *>(t->cellWidget(r, 0))->currentText() + QLatin1Char(' ') +
                   static_cast<QComboBox *>(t->cellWidget(r, 1))->currentText();
    return out;
}

void chooseChannel(const HeatsDialog &d, int row, const QString &text) {
    auto *c = static_cast<QComboBox *>(find<QTableWidget>(d, "lineup")->cellWidget(row, 1));
    c->setCurrentIndex(c->findText(text));
}
}  // namespace

// Pulsar History... y devolver su ventana, ya abierta: el clic no bloquea (en la web, Qt wasm, no se puede). Si
// bloquea, a los 2 s se cierra sola y no hay ventana
QDialog *openHistory(QPushButton *history) {
    QDialog *const owner = qobject_cast<QDialog *>(history->window());
    QTimer::singleShot(2000, history, [owner] {
        auto *m = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (m && m != owner) m->reject();
    });
    history->click();
    auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    return d && d != owner ? d : nullptr;
}

// Probar la conexion con RotorHazard (Test connection) desde la ventana: lo que dice al lado del circulo y su color
void testConnection() {
    FakeRotorHazard rh;
    HeatsDialog d(heats::Roster{});
    d.show();
    auto *addr = find<QLineEdit>(d, "rotorHazard");
    auto *test = find<QPushButton>(d, "rotorHazardTest");
    auto *status = find<QLabel>(d, "rotorHazardStatus");
    const auto dot = [&] {
        const QImage i = find<QLabel>(d, "rotorHazardDot")->grab().toImage();
        return i.pixelColor(i.width() / 2, i.height() / 2);
    };
    const auto green = [&] { return dot().green() > dot().red() + 40; };
    // el ambar (probando) no es rojo
    const auto red = [&] { return dot().red() > dot().green() + 80; };
    // pulsar y esperar a que acabe (mientras prueba, el boton esta apagado)
    const auto press = [&] {
        test->click();
        for (int i = 0; i < 100 && !test->isEnabled(); i++) QTest::qWait(50);
    };
    // la palabra junto al circulo; debajo de la direccion, que hacer (solo si falla)
    const auto says = [&](const char *word, const char *help) {
        const auto *detail = find<QLabel>(d, "rotorHazardDetail");
        return status->text() == QLatin1String(word) && detail->isVisible() == (*help != 0) &&
               detail->text().contains(QLatin1String(help));
    };
    const auto seen = [&] { return status->text() + QStringLiteral(" / ") + find<QLabel>(d, "rotorHazardDetail")->text(); };
    check(!test->isEnabled() && !green() && !red() && says("Not used", ""),
          "probar: sin direccion, el boton apagado y el circulo gris", seen());

    addr->setText(rh.address());
    check(test->isEnabled() && !green() && !red() && says("Not tested", ""), "probar: con direccion, sin probar", seen());
    rh.body = rhState(QStringLiteral("Final"), QStringLiteral("ready"), QStringLiteral("Ana=5658"));
    test->click();
    check(!test->isEnabled() && says("Connecting...", "") && !green() && !red(), "probar: mientras contesta, lo dice",
          seen());
    press();
    check(green() && says("Connected", ""), "probar: conecta, circulo verde", seen());
    const int asked = rh.requests;
    QTest::qWait(1200);
    check(asked == 1 && rh.requests == asked, "probar: pregunta una sola vez", QString::number(rh.requests));

    addr->setText(rh.address() + QLatin1Char('/'));
    check(!green() && !red() && says("Not tested", ""), "probar: otra direccion, lo de antes ya no vale", seen());
    setColourBlind(true);
    press();
    check(dot() == goodColour(), "probar: con los colores para daltonicos, el suyo (azul)", dot().name());
    setColourBlind(false);
    rh.body = R"({"format": 2})";
    press();
    check(red() && says("Different version", "update"), "probar: otra version del plugin, rojo", seen());
    rh.status = "404 NOT FOUND";
    rh.body = "<html>Not Found</html>";
    press();
    check(red() && says("No plugin", "install it"), "probar: sin el plugin, rojo y lo que hay que hacer", seen());
    QTest::qWait(100);  // la ventana le hace sitio
    const auto *detail = find<QLabel>(d, "rotorHazardDetail");
    check(detail->height() >= detail->heightForWidth(detail->width()), "probar: lo que hay que hacer, entero a la vista",
          QStringLiteral("%1 de %2").arg(detail->height()).arg(detail->heightForWidth(detail->width())));
    rh.close();
    press();
    check(red() && says("No answer", "is it on"), "probar: no contesta, rojo", seen());
    addr->setText(QStringLiteral("http://"));
    press();
    check(red() && says("Not valid", "not an address"), "probar: una direccion que no vale, rojo", seen());
    // la x del campo: borra la direccion, y al aceptar deja de usarse
    auto *x = addr->findChild<QToolButton *>();
    check(x && x->isVisible(), "borrar: con direccion, una x dentro del campo");
    if (x) x->click();
    check(addr->text().isEmpty() && !test->isEnabled() && !red() && says("Not used", ""),
          "borrar: sin direccion, sin usar y el circulo gris", seen());
    find<QDialogButtonBox>(d, "heatsButtons")->button(QDialogButtonBox::Ok)->click();
    check(d.result() == QDialog::Accepted && d.rotorHazard().isEmpty(), "borrar: se acepta sin direccion");
}

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    HeatsDialog d{heats::Roster{}};
    auto *pilots = find<QListWidget>(d, "pilots");
    auto *heatList = find<QListWidget>(d, "heats");
    auto *error = find<QLabel>(d, "heatsError");

    find<QPushButton>(d, "addPilot")->click();
    find<QPushButton>(d, "addPilot")->click();
    check(texts(pilots) == QStringList({"Pilot 1", "Pilot 2"}), "pilotos: dos altas con nombre provisional",
          texts(pilots).join(" / "));
    pilots->item(0)->setText(QStringLiteral(" Ana "));
    check(d.roster().pilots.value(0).name == QStringLiteral("Ana") && pilots->item(0)->text() == QStringLiteral("Ana"),
          "pilotos: cambiar el nombre en la lista");
    pilots->item(0)->setText(QString());
    check(d.roster().pilots.value(0).name == QStringLiteral("Ana") && pilots->item(0)->text() == QStringLiteral("Ana"),
          "pilotos: un nombre vacio no vale, vuelve el de antes");

    check(!find<QPushButton>(d, "addToHeat")->isEnabled(), "sin manga: no se puede poner a nadie");
    find<QPushButton>(d, "addHeat")->click();
    check(texts(heatList) == QStringList({"Heat 1"}) && heatList->currentRow() == 0, "mangas: alta, elegida");
    find<QPushButton>(d, "addToHeat")->click();
    find<QPushButton>(d, "addToHeat")->click();
    check(lineup(d) == QStringList({"Ana R1", "Pilot 2 R2"}),
          "manga: cada piloto que se pone, con el primer canal libre", lineup(d).join(" / "));
    check(!find<QPushButton>(d, "addToHeat")->isEnabled(), "manga: con todos los pilotos dentro, no se puede poner mas");

    chooseChannel(d, 1, QStringLiteral("R1"));
    check(lineup(d) == QStringList({"Ana R1", "Pilot 2 R2"}) && error->text().contains(QStringLiteral("R1")),
          "manga: un canal que ya es de otro no se acepta, y se dice", error->text());
    chooseChannel(d, 1, QStringLiteral("R3 HDZero"));
    check(heats::pinsOf(d.roster().heats.value(0)) == QStringList({"R1", "hdz:R3"}) && error->text().isEmpty(),
          "manga: Pilot 2 en R3 HDZero", heats::pinsOf(d.roster().heats.value(0)).join(" / "));

    auto *who = static_cast<QComboBox *>(find<QTableWidget>(d, "lineup")->cellWidget(0, 0));
    who->setCurrentIndex(who->findText(QStringLiteral("Pilot 2")));
    check(lineup(d) == QStringList({"Ana R1", "Pilot 2 R3 HDZero"}) && error->text().contains(QStringLiteral("Pilot 2")),
          "manga: un piloto que ya esta en ella no se pone dos veces", error->text());

    find<QPushButton>(d, "addHeat")->click();
    check(texts(heatList) == QStringList({"Heat 1", "Heat 2"}) && heatList->currentRow() == 1 && lineup(d).isEmpty(),
          "mangas: la segunda, vacia y elegida");
    heatList->item(1)->setText(QStringLiteral("Final"));
    check(d.roster().heats.value(1).name == QStringLiteral("Final"), "mangas: cambiar el nombre en la lista");
    find<QPushButton>(d, "addToHeat")->click();
    check(lineup(d) == QStringList({"Ana R1"}), "Final: Ana en R1", lineup(d).join(" / "));

    heatList->setCurrentRow(0);
    find<QTableWidget>(d, "lineup")->setCurrentCell(0, 0);
    find<QPushButton>(d, "removeFromHeat")->click();
    check(lineup(d) == QStringList({"Pilot 2 R3 HDZero"}), "Heat 1: quitar a Ana", lineup(d).join(" / "));

    pilots->setCurrentRow(1);
    find<QPushButton>(d, "removePilot")->click();
    check(texts(pilots) == QStringList({"Ana"}) && lineup(d).isEmpty(), "borrar a Pilot 2: sale de su manga");

    heatList->setCurrentRow(0);
    find<QPushButton>(d, "removeHeat")->click();
    check(texts(heatList) == QStringList({"Final"}) && lineup(d) == QStringList({"Ana R1"}),
          "borrar Heat 1: queda Final, a la vista", lineup(d).join(" / "));

    // En un movil (Pixel: 412 x 860 en vertical, 860 x 412 en horizontal; en la web la ventana es la pagina) las dos
    // ventanas, a pantalla completa (sin una ventana flotante que parece rara); en vertical, las mangas debajo de los
    // pilotos. En un ordenador, flotantes, de su tamano y al lado
    for (const QSize page : {QSize(412, 860), QSize(860, 412), QSize(1280, 800)}) {
        QWidget host;
        host.resize(page);
        host.show();
        heats::Roster one;
        heats::addPilot(one, QStringLiteral("Ana"));
        HeatsDialog m{one, pilotlog::Log{}, &host};
        m.show();
        QApplication::processEvents();
        bool historyFull = false;  // la del historial (History...), que se abre desde esta
        QSize history;
        find<QListWidget>(m, "pilots")->setCurrentRow(0);
        if (QDialog *h = openHistory(find<QPushButton>(m, "pilotHistory"))) {
            historyFull = h->windowState() & Qt::WindowFullScreen;
            history = h->size();
            h->accept();
        }
        const QRect pl(find<QListWidget>(m, "pilots")->mapTo(&m, QPoint()), find<QListWidget>(m, "pilots")->size());
        const QRect hl(find<QListWidget>(m, "heats")->mapTo(&m, QPoint()), find<QListWidget>(m, "heats")->size());
        const bool full = m.windowState() & Qt::WindowFullScreen;
        const QString seen = QStringLiteral("%1x%2").arg(m.width()).arg(m.height());
        if (page.width() < 600) {
            check(full && historyFull, "movil en vertical: mangas e historial, a pantalla completa", seen);
            check(hl.top() > pl.bottom(), "movil en vertical: mangas debajo de los pilotos", seen);
            // y nada mas ancho que la pantalla, tambien con la letra de la web (16 px) y textos mas largos (espanol:
            // "Anadir piloto a la manga" + "Quitar de la manga" no caben uno al lado del otro): un boton por linea
            const QFont before = QApplication::font();
            QFont big = before;
            big.setPixelSize(16);
            QApplication::setFont(big);
            HeatsDialog wide{one, pilotlog::Log{}, &host};
            const auto below = [&](const char *a, const char *b) {
                const QWidget *x = find<QWidget>(wide, a), *y = find<QWidget>(wide, b);
                return y->mapTo(&wide, QPoint()).y() > x->mapTo(&wide, QPoint()).y();
            };
            wide.show();
            QApplication::processEvents();
            check(wide.minimumSizeHint().width() <= page.width() && below("addPilot", "removePilot") &&
                      below("addHeat", "removeHeat") && below("addToHeat", "removeFromHeat"),
                  "movil en vertical: con letra grande cabe a lo ancho, un boton por linea",
                  QString::number(wide.minimumSizeHint().width()));
            QApplication::setFont(before);
        } else if (page.height() < 500) {
            check(full && historyFull, "movil en horizontal: mangas e historial, a pantalla completa", seen);
        } else {
            check(!full && !historyFull && hl.left() > pl.right() && history.width() == 760,
                  "ordenador: flotantes, de su tamano, mangas al lado",
                  seen + QStringLiteral(" / %1x%2").arg(history.width()).arg(history.height()));
        }
    }

    {
        // el historial del piloto elegido (src/pilot_log.h): su resumen, sus mejores canales y sus carreras
        heats::Roster r;
        const QString ana = heats::addPilot(r, QStringLiteral("Ana")), bea = heats::addPilot(r, QStringLiteral("Bea"));
        const QDateTime t0(QDate(2026, 12, 20), QTime(18, 30));
        const auto line = [&](int day, const char *ch, float q, bool seen) {
            pilotlog::Entry e;
            e.pilotId = ana;
            e.when = t0.addDays(day);
            e.heat = QStringLiteral("Heat 1");
            e.channels = {QString::fromLatin1(ch)};
            e.sweeps = 50;
            e.seen = seen ? 45 : 0;
            e.quality = q;
            e.snrMed = q + 6;
            e.snrLow = q + 2;
            e.lostPct = seen ? 8 : 0;
            e.serious = seen && q < 10 ? 2 : 0;
            return e;
        };
        pilotlog::Log log;
        log.add({line(0, "R1", 20, true), line(1, "R3", 6, true), line(2, "R1", 0, false)});
        HeatsDialog h(r, log);
        auto *list = find<QListWidget>(h, "pilots");
        auto *history = find<QPushButton>(h, "pilotHistory");
        list->setCurrentRow(-1);
        check(!history->isEnabled(), "historial: sin piloto elegido, el boton apagado");
        list->setCurrentRow(0);
        QString summary, channels;
        QStringList rows;
        QDialog *d = openHistory(history);
        check(d != nullptr, "historial: se abre sin bloquear (en la web no se puede, sin exec)");
        if (d) {
            summary = find<QLabel>(*d, "pilotSummary")->text();
            channels = find<QLabel>(*d, "pilotChannels")->text();
            const auto *t = find<QTreeWidget>(*d, "pilotRaces");
            for (int i = 0; i < t->topLevelItemCount(); i++) {
                QStringList cells;
                for (int c = 0; c < t->columnCount(); c++) cells << t->topLevelItem(i)->text(c);
                rows << cells.join(QStringLiteral(" | "));
            }
            d->accept();
        }
        for (const QString &l : rows) std::printf("    %s\n", qUtf8Printable(l));
        check(summary.contains(QStringLiteral("Races: 3")) && summary.contains(QStringLiteral("13 dB")) &&
                  summary.contains(QStringLiteral("not seen in 1")),
              "historial de Ana: 3 carreras, calidad mediana 13 dB, en una no se la vio", summary);
        check(channels.indexOf(QStringLiteral("R1")) >= 0 && channels.indexOf(QStringLiteral("R1")) <
                                                                    channels.indexOf(QStringLiteral("R3")),
              "historial de Ana: R1 antes que R3 (mejor calidad)", channels);
        check(rows.size() == 3 && rows[0].contains(QStringLiteral("not seen")) && rows[1].contains(QStringLiteral("R3")) &&
                  rows[1].contains(QStringLiteral("Heat 1")) && rows[2].contains(QStringLiteral("20 dB")),
              "historial de Ana: sus carreras, de la mas nueva a la mas vieja");
        list->setCurrentRow(1);
        summary.clear();
        if (QDialog *d2 = openHistory(history)) {
            summary = find<QLabel>(*d2, "pilotSummary")->text();
            d2->accept();
        }
        check(summary.contains(QStringLiteral("No races")), "historial de Bea: aun sin carreras", summary);
        (void)bea;
    }
    {
        // la direccion de RotorHazard (su plugin fpvpitscope-rotorhazard): se escribe aqui y se comprueba al aceptar
        const auto ok = [](HeatsDialog &d) {
            find<QDialogButtonBox>(d, "heatsButtons")->button(QDialogButtonBox::Ok)->click();
            return d.result() == QDialog::Accepted;
        };
        HeatsDialog d(heats::Roster{});
        d.setRotorHazard(QStringLiteral("10.0.0.2"));
        auto *addr = find<QLineEdit>(d, "rotorHazard");
        check(addr->text() == QStringLiteral("10.0.0.2"), "RotorHazard: la direccion guardada, a la vista");
        addr->setText(QStringLiteral("http://"));
        check(!ok(d) && find<QLabel>(d, "heatsError")->text().contains(QStringLiteral("address")),
              "RotorHazard: una direccion que no vale, no se acepta y se dice",
              find<QLabel>(d, "heatsError")->text());
        addr->setText(QStringLiteral("  192.168.1.50 "));
        check(ok(d) && d.rotorHazard() == QStringLiteral("192.168.1.50"), "RotorHazard: la direccion, sin espacios");
        HeatsDialog none(heats::Roster{});
        check(ok(none) && none.rotorHazard().isEmpty(), "RotorHazard: sin direccion, vale (no se usa)");
    }
    testConnection();
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "TODO OK");
    return failures ? 1 : 0;
}
