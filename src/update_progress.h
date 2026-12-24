#pragma once
#include <QString>
#include <QWidget>

class QLabel;
class QProgressBar;

// Mientras la app se actualiza (src/self_update.h): una ventana pequena con la version, el paso y una barra. Sin ella,
// al pulsar Actualizar la app se cerraba y al rato se abria sola, sin saber que pasaba. La ensena la version vieja
// mientras instala y hasta que la nueva, ya arrancada, ensena la suya igual (en el mismo sitio) hasta abrir la ventana
// principal (main.cpp).
class UpdateProgress : public QWidget {
    Q_OBJECT
public:
    explicit UpdateProgress(const QString &version);
    void setInstalled(int files, int total);
    void setOpening();
    // ensenarla y pintarla ya: quien la usa esta ocupado y no vuelve al bucle de eventos
    void showNow();

private:
    QLabel *step_;
    QProgressBar *bar_;
};
