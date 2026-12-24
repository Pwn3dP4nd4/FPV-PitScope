#pragma once
#include <QDateTime>
#include <QElapsedTimer>
#include <QVector>
#include <QWidget>

#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "race_monitor.h"
#include "race_record.h"

class QComboBox;
class QBoxLayout;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QToolButton;
class QAction;
class QMenu;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QTimer;
class QFont;

// Historial de las carreras de una ventana del analizador (src/channel_analyzer.h, pestana Historial): lo que ha ido
// avisando y recomendando el seguimiento, los cambios aplicados y el resumen final. Por piloto (cual ha tenido mas
// problemas y cuales, por categoria) o todo seguido; se copia o se guarda en CSV / texto.
class RaceHistory : public QWidget {
    Q_OBJECT
public:
    using Ev = racerec::Ev;
    using Cat = racerec::Cat;
    static Cat category(Ev k) { return racerec::category(k); }

    explicit RaceHistory(QWidget *parent = nullptr);
    // pantalla estrecha (movil): las filas de arriba y de botones, apiladas (ChannelAnalyzer::setCompact)
    void setCompact(bool on);

    // Empieza una carrera: un piloto por canal fijado (por orden), con su canal (channels[i]); el reloj, a 0
    // who: el piloto de cada canal, si viene de una manga guardada (src/heats.h); si no, se le llama por su numero
    struct Who {
        QString id, name;
    };
    void beginRace(const std::vector<race::ChannelHealth> &pilots, const QStringList &channels,
                   const QVector<Who> &who = {});
    // como le va a cada piloto de la carrera en marcha (race::Monitor::health(); tras moverlo, solo su canal nuevo)
    void syncHealth(const std::vector<race::ChannelHealth> &health);
    // un barrido de la carrera en marcha (race::Monitor::health() tras update(); sweep: race::Monitor::sweeps()): la
    // SNR de cada piloto, para la grafica del informe; si vuelve a verse a uno tras un corte, el evento Lost
    void addSweep(int sweep, const std::vector<race::ChannelHealth> &health);
    // las vueltas del piloto pilot de la ultima carrera, todas otra vez (el cronometrador las corrige, tambien ya
    // parada); sus tiempos, con el reloj de raceS()
    void setLaps(int pilot, const QVector<racerec::Lap> &laps);
    // s desde que empezo la ultima carrera; sigue contando al pararla. 0 sin ninguna
    double raceS() const { return raceClock_.isValid() ? raceClock_.elapsed() / 1000.0 : 0; }
    // pilot: indice en la carrera en marcha (= fijado); -1 = de toda la carrera. sweep: race::Monitor::sweeps()
    // stats: como iba ese piloto en ese momento (healthText), aparte del detalle; to: Move, a que canal
    void addEvent(Ev kind, int sweep, const QString &channel, const QString &what, const QString &detail = QString(),
                  int pilot = -1, const QString &stats = QString(), const QString &to = QString());
    // La imagen del empeoramiento episode (race::Evidence) del piloto pilot de la carrera en marcha: la primera, un
    // evento Shot nuevo; las siguientes del mismo episodio lo sustituyen, al final de la cronologia (su hora)
    void addShot(int pilot, int episode, int sweep, const QString &channel, const QImage &image,
                 const QString &detail);
    // El empeoramiento episode del piloto pilot de la carrera en marcha empieza (su video ha empeorado) o acaba (se
    // ha recuperado, o se le ha movido de canal): la hora de cada cosa, para el informe
    void episodeStarted(int pilot, int episode);
    void episodeEnded(int pilot, int episode);
    // la carrera en marcha ha acabado (parada, o empieza otra con otros fijados): se guarda automaticamente, si
    // se ha pedido (engranaje: su informe, sus datos o los dos, en autosaveDir())
    void raceEnded();
    // esta en una ventana suya (el texto de su boton: volver a la pestana)
    void setInWindow(bool on);
    // Limpiar: los eventos y las carreras terminadas; keepCurrent: la ultima sigue (sus eventos nuevos van a ella)
    void clear(bool keepCurrent);
    int eventCount() const { return events_.size(); }
    // lo apuntado (para el historial por piloto, src/pilot_log.h, al acabar cada carrera)
    const QVector<racerec::Race> &races() const { return races_; }
    const QVector<racerec::Event> &events() const { return events_; }
    // la tabla por piloto otra vez (su video, en vivo, con la pestana a la vista)
    void refreshPilots() { rebuildPilotView(); }

    // Guardar lo apuntado en los ajustes, en key (poco despues de cada cambio), y recuperar ya lo que hubiera: la
    // version web, que lo pierde al recargar la pagina. Una carrera que iba en marcha se da por acabada
    void keepIn(const QString &key);

    // SNR, calidad, cortes...; summary: con los barridos (para el resumen)
    static QString healthText(const race::ChannelHealth &h, bool summary);


signals:
    void eventsChanged(int count);  // para el titulo de la pestana
    void clearRequested();          // el boton Limpiar: quien lo tiene sabe si hay una carrera en marcha
    void windowToggled();           // el boton "Open in window" / "Back to the tab": quien lo tiene lo mueve

protected:
    void changeEvent(QEvent *e) override;

private:
    using RaceEvent = racerec::Event;
    using PilotRec = racerec::Pilot;
    using RaceRec = racerec::Race;
    using PilotRow = racerec::Row;

    void retranslate();
    QString catName(Cat c) const;
    const RaceRec *raceRec(int no) const;
    QString pilotLabel(int race, int pilot, bool withRace) const;  // "Pilot 2 (R3 → R2)"
    int histRace() const;  // la carrera elegida arriba; 0 = todas
    bool histShows(const RaceEvent &e) const;
    void addHistRow(int index);           // events_[index], a la vista cronologica
    void pushEvent(const RaceEvent &e);   // a events_ y a las dos vistas
    // un evento de la carrera en marcha, con su hora (addEvent sin apuntarlo)
    RaceEvent makeEvent(Ev kind, int sweep, const QString &channel, const QString &what, const QString &detail,
                        int pilot, const QString &stats = QString()) const;
    void addDropout(int sweep, int pilot);  // si el piloto pilot acaba de volver tras un corte, su evento Lost
    static void setShotCell(QTreeWidgetItem *it, int col, const RaceEvent &e, int index);  // la miniatura
    void showShot(int index);  // la imagen de events_[index], en grande
    QString shotFile(const RaceEvent &e) const;  // su nombre de fichero al guardar
    void rebuild();  // las dos vistas (cambia la carrera elegida, Limpiar, idioma)
    QVector<PilotRow> pilotRows() const;  // de la carrera elegida, de mas a menos problemas
    QTreeWidgetItem *addPilotRow(const PilotRow &r, bool withRace, const QFont &bold);
    QString verdictText(const QVector<PilotRow> &rows, bool withRace) const;  // "Most trouble: ..."
    void rebuildPilotView();
    // el constructor, por bloques
    QHBoxLayout *buildTop();
    QWidget *buildPilotView();
    QWidget *buildTimeline();
    QHBoxLayout *buildButtons();
    void showPilotEvents();  // eventos del piloto elegido, por categoria
    static constexpr int kGroups = int(Cat::Info) + 1;  // grupos de pilotEvents_: uno por categoria
    struct GroupsShown {  // como estaban los grupos de pilotEvents_ antes de rehacerlos
        bool open[kGroups] = {}, empty[kGroups] = {};
    };
    GroupsShown groupsShown() const;
    void showPilotInfo(int race, int pilot);
    std::array<int, kGroups> addPilotEvents(int race, int pilot);
    void setGroupStates(const std::array<int, kGroups> &count, const GroupsShown *was);
    void sizeEventColumns();
    void countChanged();     // los botones (sin eventos no hay nada que copiar) y eventsChanged
    // de un corte (Lost) o de un video flojo (Shot, su empeoramiento): de cuando a cuando (s desde el seguimiento);
    // nada en otro evento o si aun no ha acabado
    std::optional<std::pair<double, double>> eventSpan(const RaceEvent &e) const;
    // el empeoramiento de la imagen de un video flojo (Shot); nada si no es una o no se apunto
    const racerec::Episode *episodeOf(const RaceEvent &e) const;
    // cuando empezo: un video flojo, su empeoramiento (su evento es el de su peor momento); un corte, cuando se le
    // dejo de ver (su evento, cuando se le volvio a ver); lo demas, cuando paso
    QDateTime startedAt(const RaceEvent &e) const;
    // imagesDir: con el nombre del fichero de cada imagen (guardadas ahi); vacio, sin ellos. race: solo esa carrera
    // (0: todas)
    QString historyText(bool csv, const QString &imagesDir = QString(), int race = 0) const;
    void askClear();  // el boton Limpiar: pregunta antes (se lleva las imagenes y no se puede deshacer)
    void save();
    // el boton Informe: escribirlo y abrirlo en el navegador; si la carrera ya tiene el suyo, pregunta si abrirlo
    void saveReport();
    void saveNewReport();  // preguntar donde, escribirlo, recordarlo (los guardados) y abrirlo
    void savePdf();  // el boton PDF: el mismo informe, en PDF; preguntar donde, escribirlo y abrirlo
    void reportSaved(const QString &fn);  // un informe guardado a mano (pagina o PDF): decirlo, recordarlo y abrirlo
    int reportRace() const;  // la carrera del informe: la elegida arriba o, con todas, si solo hay una, esa; 0 si no
    QString existingReport() const;  // el informe que se guardo solo al acabar reportRace(); vacio si no lo hay
    void openReport(const QString &fn);  // en el navegador
    static void rememberReport(const QString &fn);  // uno guardado a mano, para la lista de los guardados
    void fillReportsMenu();  // la lista de los guardados (histReports_), al abrirla: los que haya en ese momento

    QVector<RaceEvent> events_;  // de todas las carreras de esta ventana (Limpiar las quita)
    QVector<RaceRec> races_;
    QVector<racerec::Episode> episodes_;  // los empeoramientos (episodeStarted), para el informe
    QElapsedTimer raceClock_;
    QBoxLayout *topRow_ = nullptr, *buttonRow_ = nullptr;  // buildTop, buildButtons: en compacto, apiladas
    QComboBox *histRace_ = nullptr, *histView_ = nullptr;
    QLabel *histVerdict_ = nullptr, *pilotInfo_ = nullptr;
    QStackedWidget *histStack_ = nullptr;
    QTreeWidget *pilotTable_ = nullptr, *pilotEvents_ = nullptr;
    bool pilotPicked_ = false;  // el usuario ha elegido un piloto (si no, se muestra el de mas problemas)
    int shownRace_ = -1, shownPilot_ = -2;  // el piloto de pilotEvents_ (al rehacerlo, conservar lo abierto)
    QTreeWidget *histTable_ = nullptr;
    QLabel *histHint_ = nullptr;
    QPushButton *histCopy_ = nullptr, *histSave_ = nullptr, *histClear_ = nullptr;
    QPushButton *histReport_ = nullptr;
    QToolButton *histPdf_ = nullptr;  // sin marco: con el de un boton normal, la ventana mas estrecha no cabia
    QToolButton *histAuto_ = nullptr;  // engranaje, junto a Generar informe: el autoguardado (solo icono)
    QToolButton *histReports_ = nullptr;  // carpeta, antes del engranaje: abrir los informes ya guardados
    // ---- autoguardado al acabar cada carrera (ajustes "history/...") ----
    QAction *autoTitle_ = nullptr, *autoReport_ = nullptr, *autoPdf_ = nullptr, *autoCsv_ = nullptr, *autoDir_ = nullptr,
            *autoOpen_ = nullptr;
    QMenu *buildAutosaveMenu();
    static QString autosaveDir();
    void chooseAutosaveDir();
    // escribir el informe / los datos (CSV o texto, con las imagenes en una carpeta al lado) de la carrera race (0:
    // todas) en fn; false si no se pudo
    // exported: los datos que se acaban de guardar al lado (writeExport), cuyas imagenes enlaza; vacio, dentro
    bool writeReport(const QString &fn, int race, const QString &exported = QString());
    bool writePdf(const QString &fn, int race);
    bool writeReportFile(const QString &fn, const QByteArray &bytes);  // si no se puede, lo dice
    bool writeExport(const QString &fn, int race);
    static QString imagesDir(const QString &exported);  // la carpeta de las imagenes de unos datos exportados
    // ---- lo apuntado, guardado en los ajustes (keepIn) ----
    QString keptIn_;
    QTimer *keepTimer_ = nullptr;
    void changed();  // algo apuntado ha cambiado: se guardara en un momento
    void keepNow();
    QToolButton *histWindow_ = nullptr;  // solo icono: con texto, la ventana mas estrecha no cabia
    bool inWindow_ = false;
};
