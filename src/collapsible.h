#pragma once
#include <QString>
#include <QWidget>

class QToolButton;

// Un bloque que se pliega con un boton de cabecera (flecha y titulo), y lo recuerda en el .ini: la leyenda de las
// graficas de los analizadores, que ocupa casi tanto como la grafica y deja de hacer falta cuando ya se conoce, y
// las explicaciones del de ELRS. El boton se llama "<name>Toggle" y el bloque "<name>" (objectName, para las
// pruebas). initial: como esta la primera vez.
class Collapsible : public QWidget {
public:
    enum class Initial { Open, Closed };
    Collapsible(QWidget *body, const QString &name, const QString &settingsKey, Initial initial = Initial::Open);
    void setTitle(const QString &title);

private:
    void setOpen(bool open);

    QToolButton *toggle_;
    QWidget *body_;
    QString key_;
    bool open_ = true;
};
