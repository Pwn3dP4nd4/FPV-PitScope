#pragma once
// Manejar las ventanas de los analizadores (src/channel_analyzer.h, src/elrs_analyzer.h) como el usuario: por sus
// controles (objectName), sin entrar en su estado. Para las pruebas y las capturas de test/.
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QLineEdit>
#include <QFrame>
#include <QImage>
#include <QMouseEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextDocument>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>

#include "action_button.h"
#include "channel_analyzer.h"
#include "spectrum_view.h"
#include "waterfall_view.h"

namespace drive {

template <class T>
T *find(const QWidget *w, const char *name) {
    T *c = w->findChild<T *>(QString::fromLatin1(name));
    if (!c) {
        std::fprintf(stderr, "analyzer_driver: no hay %s\n", name);
        std::abort();
    }
    return c;
}

// El menu del clic derecho en pos de w; nullptr si no sale o si bloquea hasta cerrarse (con exec(): en la web, Qt wasm
// de un hilo, la app se para). Si bloquea, un temporizador lo cierra
inline QMenu *contextMenu(QWidget *w, const QPoint &pos) {
    const auto inside = std::make_shared<bool>(true);
    QTimer::singleShot(0, [inside] {
        if (QWidget *m = QApplication::activePopupWidget(); m && *inside) m->close();
    });
    QContextMenuEvent e(QContextMenuEvent::Mouse, pos, w->mapToGlobal(pos));
    QApplication::sendEvent(w, &e);
    *inside = false;
    return qobject_cast<QMenu *>(QApplication::activePopupWidget());
}

// Elegir una opcion de un menu abierto, como con un clic: se cierra y actua
inline void pick(QMenu *m, QAction *a) {
    m->setActiveAction(a);
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(m, &enter);
}

// El proximo dialogo de ficheros que se abra (QFileDialog::getSaveFileName / getOpenFileName), con el nombre fn. Sin
// dialogos nativos (offscreen) es el de Qt y se llena como lo haria el usuario. Sin nombre, se cancela: aceptar
// tomaria el que propone el dialogo, en la carpeta del usuario
// Con ms, cuando el dialogo no se abre en el acto
inline void answerFileDialog(const QString &fn, int ms = 0) {
    QTimer::singleShot(ms, [fn] {
        if (auto *d = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            if (fn.isEmpty()) {
                d->reject();
                return;
            }
            d->selectFile(fn);
            // con el foco en el nombre, selectFile cambia la carpeta pero deja el nombre propuesto: se escribe
            if (auto *name = d->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))) name->setText(fn);
            QMetaObject::invokeMethod(d, "accept");  // el boton Guardar / Abrir (accept es protegido)
        }
    });
}

// Pulsar b, que abre el dialogo de guardar, y guardar con el nombre fn (vacio: se cancela)
inline void saveAs(QAbstractButton *b, const QString &fn) {
    if (fn.isEmpty()) std::fprintf(stderr, "analyzer_driver: saveAs sin nombre de fichero, se cancela\n");
    answerFileDialog(fn);
    b->click();
}

// Una opcion del menu Export... del espectro que abre el dialogo de guardar ("exportCsv", "exportPng"): guardar en fn
inline void exportAs(QWidget &w, const char *option, const QString &fn) {
    answerFileDialog(fn);
    find<QAction>(&w, option)->trigger();
}

// Export... > compartir la medida, y a su aviso, este boton ("publishMeasurement", "saveMeasurement",
// "cancelMeasurement")
inline void shareMeasurement(QWidget &w, const char *answer) {
    find<QAction>(&w, "shareMeasurement")->trigger();
    find<QPushButton>(find<QDialog>(&w, "shareNotice"), answer)->click();
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // el aviso se borra al cerrarse
}

// Export... > compartir la medida > guardarla con el nombre fn (vacio: se cancela en el dialogo)
inline void saveMeasurementAs(QWidget &w, const QString &fn) {
    answerFileDialog(fn, 50);  // el dialogo se abre al cerrarse el aviso
    shareMeasurement(w, "saveMeasurement");
}

inline void setChecked(QAbstractButton *b, bool on) {
    if (b->isChecked() != on) b->setChecked(on);
}

// Empezar el analisis (boton Empezar), si no esta en marcha
template <class W>
void start(W &w) {
    if (!w.isRunning()) find<QPushButton>(&w, "start")->click();
}

// Pararlo (el mismo boton), si esta en marcha
template <class W>
void stop(W &w) {
    if (w.isRunning()) find<QPushButton>(&w, "start")->click();
}

// El raton sobre una grafica en x (a media altura), sin pulsar
inline void moveMouse(QWidget *view, int x) {
    const QPointF at(x, view->height() / 2);
    QMouseEvent move(QEvent::MouseMove, at, view->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &move);
}

// Pulsar o soltar el boton izquierdo sobre una grafica en x (a media altura)
inline void mouseButton(QWidget *view, int x, bool press) {
    const QPointF at(x, view->height() / 2);
    QMouseEvent e(press ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, at, view->mapToGlobal(at),
                  Qt::LeftButton, press ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &e);
}

// Clic (pulsar y soltar sin moverse) en x
inline void click(QWidget *view, int x) {
    moveMouse(view, x);
    mouseButton(view, x, true);
    mouseButton(view, x, false);
}

// Arrastrar con el boton izquierdo de x0 a x1
inline void drag(QWidget *view, int x0, int x1) {
    moveMouse(view, x0);
    mouseButton(view, x0, true);
    moveMouse(view, x1);
    mouseButton(view, x1, false);
}

// Sacar el raton de la grafica
inline void leave(QWidget *view) {
    QEvent e(QEvent::Leave);
    QApplication::sendEvent(view, &e);
}

// Arrastrar en fracciones del ancho de la grafica (las capturas, --span) y sacar el raton
inline void dragFraction(QWidget *view, double f0, double f1) {
    drag(view, int(f0 * view->width()), int(f1 * view->width()));
    leave(view);
}

// Las dos imagenes son distintas en la columna x
inline bool columnDiffers(const QImage &a, const QImage &b, int x) {
    for (int y = 0; y < a.height(); y++)
        if (a.pixel(x, y) != b.pixel(x, y)) return true;
    return false;
}

// Las dos imagenes son distintas en alguna columna a menos de px de x (el medidor lleva sus puntos al MHz entero: a
// 2,4 GHz un MHz son ~8 px, y donde cae depende del ancho del margen, es decir, de la fuente)
inline bool differsNear(const QImage &a, const QImage &b, int x, int px) {
    for (int c = x - px; c <= x + px; c++)
        if (columnDiffers(a, b, c)) return true;
    return false;
}

// Pasar el raton por una grafica en x (a media altura) y sacarlo: lo pintado antes, con el raton encima y despues
struct Hover {
    QImage before, over, after;
    // con el raton encima ha cambiado algo en la columna x
    bool marksColumn(int x) const { return columnDiffers(before, over, x); }
};
inline Hover hover(QWidget *view, int x) {
    Hover h;
    view->grab();  // la primera captura aun pule el widget (fuente, estilo): no vale para comparar
    h.before = view->grab().toImage();
    moveMouse(view, x);
    h.over = view->grab().toImage();
    leave(view);
    h.after = view->grab().toImage();
    return h;
}

// El medidor de ancho de una grafica, como lo usa el usuario (con el raton fuera al capturar, salvo placing): lo
// pintado antes; tras un clic en x0 con el raton en x1; con el segundo clic en x1; tras otro clic; arrastrando de
// x0 a x1; y tras quitarlo, con dos clics fuera del eje de frecuencias (en 2 y 4)
struct Span {
    QImage before, placing, done, cleared, dragged, outside;
};
inline Span measure(QWidget *view, int x0, int x1) {
    Span s;
    view->grab();  // la primera captura aun pule el widget (fuente, estilo): no vale para comparar
    s.before = view->grab().toImage();
    click(view, x0);
    moveMouse(view, x1);
    s.placing = view->grab().toImage();
    click(view, x1);
    leave(view);
    s.done = view->grab().toImage();
    click(view, (x0 + x1) / 2);
    leave(view);
    s.cleared = view->grab().toImage();
    drag(view, x0, x1);
    leave(view);
    s.dragged = view->grab().toImage();
    click(view, (x0 + x1) / 2);
    click(view, 2);
    click(view, 4);
    leave(view);
    s.outside = view->grab().toImage();
    return s;
}

// ---- analizador de 5,8 GHz ----

inline void setCounts(ChannelAnalyzer &w, int analog, int hdzero) {
    if (analog >= 0) find<QSpinBox>(&w, "analogCount")->setValue(analog);
    if (hdzero >= 0) find<QSpinBox>(&w, "hdzeroCount")->setValue(hdzero);
}

inline SpectrumView *view(const ChannelAnalyzer &w) { return w.findChild<SpectrumView *>(); }
// La cascada bajo la grafica (nullptr si no hay)
inline WaterfallView *waterfall(const ChannelAnalyzer &w) { return w.findChild<WaterfallView *>(); }

// Las filas de la pestana Canales: su canal (y su piloto), con [x] o [ ] si tiene casilla para fijarlo; las de titulo, "# titulo"
inline QStringList adviceRows(const ChannelAnalyzer &w) {
    QStringList l;
    const auto *t = find<QTreeWidget>(&w, "advice");
    for (int i = 0; i < t->topLevelItemCount(); i++) {
        const QTreeWidgetItem *it = t->topLevelItem(i);
        const QVariant box = it->data(0, Qt::CheckStateRole);
        l << (it->isFirstColumnSpanned() ? QStringLiteral("# ") + it->text(0)
                                         : (!box.isValid()               ? QString()
                                            : box.toInt() == Qt::Checked ? QStringLiteral("[x] ")
                                                                         : QStringLiteral("[ ] ")) +
                                               it->text(2));
    }
    return l;
}

// La tarjeta de la respuesta, entera: los canales y, debajo, los avisos (con su HTML)
inline QString answer(const ChannelAnalyzer &w) {
    return find<QLabel>(&w, "headline")->text() + QLatin1Char(' ') + find<QLabel>(&w, "summary")->text();
}

// Los canales fijados, como en la grafica (clic derecho): quitar todos y fijar estos ("R3", "hdz:R3")
inline void setPinned(ChannelAnalyzer &w, const QStringList &pins) {
    SpectrumView *v = view(w);
    emit v->unpinAllRequested();
    for (const QString &p : pins) {
        const bool hdz = p.startsWith(QLatin1String("hdz:"));
        emit v->pinToggled(hdz ? p.mid(4) : p, hdz);
    }
}

// Elegir una manga guardada (src/heats.h) por su nombre, en la cabecera ("Analysis mode": ninguna)
inline void chooseHeat(ChannelAnalyzer &w, const QString &name) {
    auto *c = find<QComboBox>(&w, "heat");
    const int i = c->findText(name);
    if (i < 0) {
        std::fprintf(stderr, "analyzer_driver: no hay la manga %s\n", qPrintable(name));
        std::abort();
    }
    c->setCurrentIndex(i);
}

// Abrir la ventana de pilotos y mangas (boton junto a la manga), hacer en ella lo de edit y aceptarla (o cancelarla)
inline void editHeats(ChannelAnalyzer &w, const std::function<void(QDialog &)> &edit, bool accept = true) {
    find<QAbstractButton>(&w, "editHeats")->click();  // se abre sin bloquear (open, como en la web)
    auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    if (!d) {
        std::fprintf(stderr, "analyzer_driver: no se ha abierto la ventana de mangas\n");
        std::abort();
    }
    edit(*d);
    accept ? d->accept() : d->reject();
}

// La primera columna de la tabla de la carrera, fila a fila: el canal y, si lo tiene, su piloto ("R3 · Ana")
inline QStringList raceRows(const ChannelAnalyzer &w) {
    const auto *t = find<QTreeWidget>(&w, "raceTable");
    QStringList out;
    for (int i = 0; i < t->topLevelItemCount(); i++) out << t->topLevelItem(i)->text(0);
    return out;
}

// Abrir el desplegable de canales de una banda ('R', 'A'...); nullptr si la banda no esta marcada
inline QFrame *openChannelMenu(ChannelAnalyzer &w, char band) {
    const QByteArray name = QByteArray("channels:") + band;
    auto *btn = find<QToolButton>(&w, name.constData());
    if (!btn->isEnabled()) return nullptr;
    btn->click();
    for (QFrame *pop : w.findChildren<QFrame *>(QStringLiteral("channelMenu")))
        if (pop->isVisible()) return pop;
    return nullptr;
}

// Los canales que no se analizan ("R2"), con el desplegable de cada banda marcada; los demas, todos
inline void setExcluded(ChannelAnalyzer &w, const QStringList &names) {
    for (char band : QByteArrayLiteral("ABEFRL")) {
        QFrame *pop = openChannelMenu(w, band);
        if (!pop) continue;
        for (QCheckBox *cb : pop->findChildren<QCheckBox *>()) {
            const QString ch = cb->text().section(QLatin1Char(' '), 0, 0);
            setChecked(cb, !names.contains(ch));
        }
        delete pop;  // (cerrado tambien se borraria, pero mas tarde: el de la banda siguiente es otro)
    }
}

// Marcar como mios en "En el aire" (clave, Pilot::airId: el canal con que se vio primero, o sus MHz); los demas, sin
// marcar
inline void setMine(ChannelAnalyzer &w, const QStringList &keys) {
    auto *air = find<QListWidget>(&w, "onTheAir");
    for (int i = 0; i < air->count(); i++) {
        QListWidgetItem *it = air->item(i);
        if (!(it->flags() & Qt::ItemIsUserCheckable)) continue;
        it->setCheckState(keys.contains(it->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
    }
}

// Anadir a "En el aire" un piloto mio sin verlo, con el boton + (canal "R3", o "hdz:R3"); false si no esta en el menu
// o el boton esta apagado
inline bool addPilot(ChannelAnalyzer &w, const QString &channel) {
    auto *btn = find<QToolButton>(&w, "addPilot");
    if (!btn->isEnabled() || !btn->menu()) return false;
    emit btn->menu()->aboutToShow();  // el menu se rehace al abrirlo
    for (QAction *a : btn->menu()->findChildren<QAction *>())
        if (a->data().toString() == channel && a->isEnabled()) {
            a->trigger();
            return true;
        }
    return false;
}

// El boton de la carrera, uno solo: empezar (relleno) o parar (con borde), como el de empezar el analisis. Su
// desplegable elige como empieza: ya, o al salir los pilotos
inline ActionButton *raceButton(const ChannelAnalyzer &w) { return find<ActionButton>(&w, "race"); }
// por el texto del boton, en el idioma que tenga (las capturas con --qm, en espanol)
inline bool raceOn(const ChannelAnalyzer &w) {
    return raceButton(w)->text() == QCoreApplication::translate("ChannelAnalyzer", "Stop race");
}
inline bool armed(const ChannelAnalyzer &w) {
    return raceButton(w)->text() == QCoreApplication::translate("ChannelAnalyzer", "Stop waiting");
}
// En el desplegable del boton: "ya" o "al salir los pilotos"
inline void chooseRaceStart(ChannelAnalyzer &w, bool whenUp) {
    find<QTabWidget>(&w, "tabs")->setCurrentIndex(1);
    const QString name = QLatin1String(whenUp ? "racePilots" : "raceNow");
    for (QAction *a : find<QToolButton>(&w, "raceMode")->menu()->actions())
        if (a->objectName() == name) a->trigger();
}
inline void setRace(ChannelAnalyzer &w, bool on) {
    find<QTabWidget>(&w, "tabs")->setCurrentIndex(on ? 1 : 0);
    if (raceOn(w) == on) return;
    if (on) chooseRaceStart(w, false);
    raceButton(w)->click();
}

// "Empezar al salir los pilotos" con este numero de pilotos (<= 0: todos los fijados)
inline void arm(ChannelAnalyzer &w, int pilots) {
    find<QTabWidget>(&w, "tabs")->setCurrentIndex(1);
    chooseRaceStart(w, true);
    auto *n = find<QSpinBox>(&w, "armCount");
    n->setValue(pilots <= 0 ? n->maximum() : pilots);
    if (!armed(w) && !raceOn(w)) raceButton(w)->click();
}

// Barridos del seguimiento de carrera, como los dice el estado de la carrera; -1 si no lo dice
inline int raceSweeps(const ChannelAnalyzer &w) {
    const QString s = find<QLabel>(&w, "raceState")->text();
    for (const char *re : {"sweep (\\d+) of", "(\\d+) sweeps\\.", "after (\\d+) sweep"}) {
        const auto m = QRegularExpression(QLatin1String(re)).match(s);
        if (m.hasMatch()) return m.captured(1).toInt();
    }
    return -1;
}

// Aplicar las recomendaciones de la carrera (boton Aplicar)
inline void apply(ChannelAnalyzer &w) { find<QPushButton>(&w, "apply")->click(); }

// El Historial, en la pestana de la carrera (su boton, en la esquina), por piloto o cronologico
inline void showHistory(ChannelAnalyzer &w, bool timeline = false) {
    find<QTabWidget>(&w, "tabs")->setCurrentIndex(1);
    find<QToolButton>(&w, "raceHistory")->click();
    find<QComboBox>(&w, "historyView")->setCurrentIndex(timeline ? 1 : 0);
}

// El Historial en su propia ventana (su boton "Open in window") o de vuelta en su pestana (el mismo boton)
inline void toggleHistoryWindow(ChannelAnalyzer &w) { find<QAbstractButton>(&w, "historyDetach")->click(); }
// Donde se ve el Historial: 1 = en una ventana suya (visible), 0 = en la pestana, -1 = en ningun sitio
inline int historyWhere(const ChannelAnalyzer &w) {
    const QWidget *h = find<QWidget>(&w, "history");
    if (h->window() != &w) return h->window()->isVisible() ? 1 : -1;
    return h->isVisibleTo(&w) ? 0 : -1;
}

// Lo que dice cada evento del Historial (vista cronologica, todas las carreras). Estas del Historial valen para la
// ventana del analizador o para el Historial solo (RaceHistory)
inline QStringList history(const QWidget &w) {
    QStringList l;
    const auto *t = find<QTreeWidget>(&w, "historyTimeline");
    for (int i = 0; i < t->topLevelItemCount(); i++) l << t->topLevelItem(i)->text(3);
    return l;
}

// Las imagenes de video flojo del Historial (vista cronologica): de cada evento con imagen, "canal | que | detalle"
inline QStringList pictures(const ChannelAnalyzer &w) {
    QStringList l;
    const auto *t = find<QTreeWidget>(&w, "historyTimeline");
    for (int i = 0; i < t->topLevelItemCount(); i++) {
        const QTreeWidgetItem *it = t->topLevelItem(i);
        if (!it->icon(3).isNull()) l << QStringLiteral("%1 | %2 | %3").arg(it->text(2), it->text(3), it->text(4));
    }
    return l;
}

// Elegir arriba en el Historial que carrera se ve (su numero; 0 = todas), como el usuario
inline void chooseRace(ChannelAnalyzer &w, int race) {
    auto *c = find<QComboBox>(&w, "historyRace");
    c->setCurrentIndex(c->findData(race));
    emit c->activated(c->currentIndex());
}
// Lo que se puede elegir arriba en el Historial (los textos del desplegable de carreras), y si se puede
inline QStringList raceChoices(const QWidget &w) {
    auto *c = find<QComboBox>(&w, "historyRace");
    QStringList l;
    for (int i = 0; i < c->count(); i++) l << c->itemText(i);
    return l;
}
inline bool raceChoiceEnabled(const ChannelAnalyzer &w) { return find<QComboBox>(&w, "historyRace")->isEnabled(); }
// "Copiar como texto": lo que deja en el portapapeles
inline QString copyHistory(ChannelAnalyzer &w) {
    find<QPushButton>(&w, "historyCopy")->click();
    return QApplication::clipboard()->text();
}
// "Limpiar historial" y, a la pregunta que hace, si (yes) o no; false si no ha preguntado
inline bool clearHistory(QWidget &w, bool yes) {
    find<QPushButton>(&w, "historyClear")->click();
    QMessageBox *ask = nullptr;
    for (QMessageBox *m : w.findChildren<QMessageBox *>())
        if (m->isVisible()) ask = m;
    if (!ask) return false;
    ask->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
    QApplication::processEvents();
    return true;
}

// Autoguardado al acabar cada carrera (el desplegable de Generar informe): una de sus opciones, por objectName
// ("autosaveReport", "autosavePdf", "autosaveCsv")
inline QAction *autosaveOption(ChannelAnalyzer &w, const char *name) { return find<QAction>(&w, name); }
// "Report..." y, en el menu que abre, el formato (por objectName: "reportHtml", "reportPdf"). En el dialogo de guardar
// se escribe fn (vacio: se cancela)
inline void chooseReport(QWidget &w, const char *format, const QString &fn) {
    find<QPushButton>(&w, "historyReport")->click();
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if (!menu) {
        std::fprintf(stderr, "analyzer_driver: Report... no ha abierto su menu\n");
        std::abort();
    }
    auto *option = find<QAction>(menu, format);
    menu->hide();
    answerFileDialog(fn);
    option->trigger();
    QApplication::processEvents();
}
// "Report..." como pagina web. Si ya hay un informe de esa carrera, pregunta: answer es la respuesta (QMessageBox::Open, abrirlo;
// Save, generar otro; Cancel). Al generarlo, en el dialogo de guardar se escribe fn (vacio: se cancela). Devuelve si
// ha preguntado
inline bool generateReport(QWidget &w, QMessageBox::StandardButton answer, const QString &fn = QString()) {
    chooseReport(w, "reportHtml", fn);  // si no pregunta, el dialogo de guardar sale ya
    QMessageBox *ask = nullptr;
    for (QMessageBox *m : w.findChildren<QMessageBox *>())
        if (m->isVisible() && m->button(QMessageBox::Open)) ask = m;
    if (!ask) return false;
    answerFileDialog(fn);
    ask->button(answer)->click();
    QApplication::processEvents();
    return true;
}
// "Report..." en PDF
inline void savePdf(QWidget &w, const QString &fn) { chooseReport(w, "reportPdf", fn); }
// El boton de los informes guardados (junto a "Report..."): las entradas de su menu al abrirlo, una por informe
inline QList<QAction *> savedReports(QWidget &w) {
    QMenu *m = find<QToolButton>(&w, "historyReports")->menu();
    emit m->aboutToShow();
    QList<QAction *> l;
    for (QAction *a : m->actions())
        if (a->objectName() == QLatin1String("savedReport")) l << a;
    return l;
}
// Del mismo menu, "Other report...": abrir uno cualquiera, el fichero fn (vacio: se cancela)
inline void openOtherReport(QWidget &w, const QString &fn) {
    savedReports(w);
    answerFileDialog(fn);
    find<QAction>(&w, "otherReport")->trigger();
}
// Los ficheros de una carpeta con esta extension ("html", "csv")
inline QStringList filesIn(const QString &dir, const QString &ext) {
    return QDir(dir).entryList({QStringLiteral("*.") + ext}, QDir::Files);
}

// La tabla por piloto del Historial, de mas a menos problemas: "R3>R2: 2 serious, 1 warnings, 1 changes (race 1)";
// lo de toda la carrera, "race: ..."
inline QStringList pilotSummary(const ChannelAnalyzer &w) {
    QStringList out;
    const auto *t = find<QTreeWidget>(&w, "historyPilots");
    for (int i = 0; i < t->topLevelItemCount(); i++) {
        const QTreeWidgetItem *it = t->topLevelItem(i);
        const int race = it->data(0, Qt::UserRole).toInt(), pilot = it->data(0, Qt::UserRole + 1).toInt();
        // "Pilot 2 (R3 → R2)": los canales entre parentesis
        const auto m = QRegularExpression(QStringLiteral("\\(([^)]*)\\)$")).match(it->text(0));
        const QString who = pilot < 0 ? QStringLiteral("race")
                            : m.hasMatch() ? m.captured(1).replace(QStringLiteral(" → "), QStringLiteral(">"))
                                           : QString::number(pilot);
        out << QStringLiteral("%1: %2 serious, %3 warnings, %4 changes (race %5)")
                   .arg(who, it->text(2), it->text(3), it->text(4), QString::number(race));
    }
    return out;
}

// Los eventos del piloto elegido en el Historial: primero lo que dice de el (sin HTML), luego cada grupo con su
// cuenta y si esta abierto ("Serious (2) [+]", "Info (1) [-]") y debajo sus eventos ("  que | +00:05 | detalle")
inline QStringList pilotEvents(const ChannelAnalyzer &w) {
    QStringList out{find<QLabel>(&w, "historyPilotInfo")->text().remove(QRegularExpression(QStringLiteral("<[^>]*>")))};
    const auto *t = find<QTreeWidget>(&w, "historyEvents");
    for (int i = 0; i < t->topLevelItemCount(); i++) {
        const QTreeWidgetItem *g = t->topLevelItem(i);
        out << g->text(0) + (g->isExpanded() ? QStringLiteral(" [+]") : QStringLiteral(" [-]"));
        for (int k = 0; k < g->childCount(); k++) {
            const QTreeWidgetItem *e = g->child(k);
            out << QStringLiteral("  %1 | %2 | %3").arg(e->text(0), e->text(1), e->text(2));
        }
    }
    return out;
}
// Abre o cierra a mano un grupo de eventos del piloto elegido (0 graves, 1 avisos, 2 cambios, 3 informacion)
inline void setEventGroupOpen(ChannelAnalyzer &w, int group, bool open) {
    find<QTreeWidget>(&w, "historyEvents")->topLevelItem(group)->setExpanded(open);
}

// La leyenda bajo la grafica (las dos ventanas): si se ve, y pulsar su boton para plegarla o desplegarla
template <class W>
bool legendShown(const W &w) {
    return find<QWidget>(&w, "legend")->isVisibleTo(&w);
}
template <class W>
void toggleLegend(W &w) {
    find<QToolButton>(&w, "legendToggle")->click();
}

// ---- analizador de 2,4 GHz ----

template <class W>
QString tips(const W &w) {
    return find<QTextBrowser>(&w, "tips")->toPlainText();
}
// la tarjeta del script Lua, sin HTML; vacia si no se muestra
template <class W>
QString lua(const W &w) {
    if (!find<QWidget>(&w, "luaCard")->isVisibleTo(&w)) return {};
    QTextDocument d;
    d.setHtml(find<QLabel>(&w, "lua")->text());
    return d.toPlainText().simplified();
}
// el veredicto que se muestra, en grande ("Clean band", "Heavy interference"...)
template <class W>
bool shows(const W &w, const QString &verdict) {
    return find<QLabel>(&w, "verdict")->text() == verdict;
}
// las filas de "En el aire": "senal | frecuencia | pico | actividad", con " (tenue)" si lleva un rato sin verse
template <class W>
QStringList detected(const W &w) {
    const auto *t = find<QTreeWidget>(&w, "detected");
    QStringList out;
    for (int r = 0; r < t->topLevelItemCount(); r++) {
        const QTreeWidgetItem *it = t->topLevelItem(r);
        QStringList cols;
        for (int c = 0; c < t->columnCount(); c++) cols << it->text(c);
        const bool dim = it->foreground(1).color().alpha() < 255;
        out << cols.join(QStringLiteral(" | ")) + (dim ? QStringLiteral(" (tenue)") : QString());
    }
    return out;
}

}  // namespace drive
