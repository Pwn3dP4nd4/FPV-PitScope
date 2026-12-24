#pragma once
#include <QObject>
#include <QString>

#include <functional>

#include "update_check.h"

class QNetworkAccessManager;

// Actualizarse sola (Windows y Linux): la version nueva se descarga y se prepara sin molestar, y se pone al pulsar
// Actualizar (la app se cierra, se instala y se vuelve a abrir). Solo en una carpeta de release (el zip de Windows o el tar.gz de
// Linux descomprimidos, con kMarker) que se pueda escribir: en una compilacion de desarrollo o instalada en el sistema
// (/usr/local), solo el aviso para descargarla.
namespace updates {

// la escriben scripts/deploy-windows.sh y scripts/package-linux.sh; borrarla, para que esa carpeta no se actualice
inline constexpr char kMarker[] = "auto-update.txt";

bool canInstallIn(const QString &appDir);
// el tar del sistema, que descomprime los dos paquetes (en Windows 10 y 11, el de System32 tambien abre zip); vacio:
// no hay
QString tarProgram();
// Pone los ficheros de from en appDir: cada uno que ya estaba, al lado con .old (en Windows, el .exe y las DLL en uso
// no se pueden borrar pero si cambiar de nombre). Si alguno no se puede poner, deshace lo hecho y devuelve false.
// Lo que no viene en el paquete se queda. last (el ejecutable): el ultimo, para que mientras tanto siga el de antes.
// Antes de tocar nada apunta en kJournal lo que va a cambiar: si se corta a mitad (la app cerrada, un apagon), recover
// lo deshace al abrir.
// progress, tras poner cada fichero: cuantos van y cuantos son
using Progress = std::function<void(int done, int total)>;
bool install(const QString &appDir, const QString &from, const QString &last = {}, const Progress &progress = {});
inline constexpr char kJournal[] = ".update-install.json";
// Deshace una instalacion que no acabo (kJournal): la version de antes, entera. true: no habia, o ya esta deshecha;
// false: algo no se pudo (se deja apuntado y los .old sin borrar, para la proxima vez)
bool recover(const QString &appDir);
// al abrir: deshace una instalacion a medias y borra los .old de la version anterior y una descarga a medias
void removeLeftovers(const QString &appDir);
// lo mas que se descarga de un paquete (el de la 0.20.0, descomprimido, ocupa 87 MB)
inline constexpr qint64 kMaxPackageBytes = 512LL * 1024 * 1024;

// Descarga el paquete, comprueba su SHA-256 y lo descomprime en appDir/.update (en el mismo disco: instalar es solo
// cambiar nombres). exeName: el ejecutable, para encontrar la carpeta de la app dentro del paquete.
class Updater : public QObject {
    Q_OBJECT
public:
    Updater(const QString &appDir, const QString &exeName, QObject *parent = nullptr);
    void fetch(const Release &release);
    // tras pulsar Actualizar, con la ventana ya cerrada: si hay una lista, la instala (true si la ha puesto)
    bool installReady(const Progress &progress = {});

signals:
    void ready(const QString &version);
    void failed(const QString &version);  // sin red, paquete distinto o roto: queda el aviso para descargarla

private:
    void extract(const QString &package, const QString &version);
    void fail(const QString &version, const char *why);
    QString staging() const;

    QString appDir_, exeName_;
    QString readyRoot_;  // la carpeta de la app ya descomprimida; vacia: ninguna lista
    bool busy_ = false;
    QNetworkAccessManager *net_;
};

}  // namespace updates
