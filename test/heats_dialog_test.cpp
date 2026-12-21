// Ventana de pilotos y mangas (src/heats_dialog.h), por sus controles, sin pantalla. Sin adaptador.
//   heats_dialog_test       sale con 1 si algun caso falla
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>

#include <cstdio>
#include <string>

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

    // En un movil en vertical (Pixel: 412 px de ancho; en la web la ventana es la pagina) cabe entera: las mangas
    // debajo de los pilotos. En un ordenador, al lado
    for (const QSize page : {QSize(412, 860), QSize(1280, 800)}) {
        QWidget host;
        host.resize(page);
        host.show();
        HeatsDialog m{heats::Roster{}, &host};
        m.show();
        QApplication::processEvents();
        const QRect pl(find<QListWidget>(m, "pilots")->mapTo(&m, QPoint()), find<QListWidget>(m, "pilots")->size());
        const QRect hl(find<QListWidget>(m, "heats")->mapTo(&m, QPoint()), find<QListWidget>(m, "heats")->size());
        const QString seen = QStringLiteral("%1x%2").arg(m.width()).arg(m.height());
        if (page.width() < 600)
            check(m.width() <= page.width() && m.height() <= page.height() && hl.top() > pl.bottom(),
                  "movil en vertical: cabe, mangas debajo de los pilotos", seen);
        else
            check(hl.left() > pl.right(), "ordenador: mangas al lado de los pilotos", seen);
    }

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "TODO OK");
    return failures ? 1 : 0;
}
