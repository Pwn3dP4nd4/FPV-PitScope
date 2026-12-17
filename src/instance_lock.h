#pragma once
#include <QLockFile>
#include <QString>

// Una sola copia de la app abierta: la segunda no puede abrir el adaptador ni el ESP32-C5 (ya los tiene la primera)
// y solo dejaba avisos en el log. La primera se queda el cerrojo (un fichero) mientras vive; otra no lo consigue y
// sabe que copia lo tiene. Si la primera murio sin soltarlo (cuelgue, corte), su pid ya no vive: QLockFile lo da por
// caducado y la nueva se lo queda.
class InstanceLock {
public:
    // waitMs: cuanto esperar si la tiene otra (la copia que se acaba de actualizar espera a que se cierre la vieja)
    explicit InstanceLock(const QString &path, int waitMs = 0);
    bool acquired() const { return acquired_; }
    qint64 ownerPid() const;  // la copia que lo tiene (0: no se sabe)

private:
    QLockFile lock_;
    bool acquired_ = false;
};

// el cerrojo de la app, junto a su log y sus datos (por usuario)
QString appLockPath();
