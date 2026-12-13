#pragma once
#include <QObject>
#include <QString>

class QLocalServer;

// Otra copia de la app le pide a la primera (la del cerrojo, src/instance_lock.h) que traiga su ventana al frente.
// La primera escucha en un canal local (QLocalServer: un socket en Linux, una tuberia con nombre en Windows); otra
// se conecta, manda "show" con su permiso de activacion y se cierra.
// El permiso: en Wayland una ventana no puede ponerse delante sola; el lanzador del escritorio le da a la copia nueva
// un permiso (XDG_ACTIVATION_TOKEN) que la primera puede usar en su lugar. Puede no haberlo (desde una terminal).
class InstanceLink : public QObject {
    Q_OBJECT
public:
    explicit InstanceLink(QObject *parent = nullptr);
    // la primera copia; un canal que quedo de una copia que se cayo se quita (la del cerrojo es esta)
    bool listen(const QString &name);
    // otra copia: true si la primera lo ha leido (colgada, no: false al cabo de un segundo)
    static bool askToShow(const QString &name, const QString &activationToken);

signals:
    void showRequested(const QString &activationToken);

private:
    QLocalServer *server_;
};

// el nombre del canal: uno por usuario (de la carpeta de datos de la app), el mismo en cada copia
QString appLinkName();
