#pragma once
#include <QString>
#include <QWidget>

class QHBoxLayout;
class QToolButton;

// Un bloque que se pliega con un boton de cabecera (flecha y titulo), y lo recuerda en el .ini: la leyenda de las
// graficas de los analizadores, que ocupa casi tanto como la grafica y deja de hacer falta cuando ya se conoce, y
// las explicaciones del de ELRS. El boton se llama "<name>Toggle" y el bloque "<name>" (objectName, para las
// pruebas). initial: como esta la primera vez.
class Collapsible : public QWidget {
public:
    enum class Initial { Open, Closed };
    Collapsible(QWidget *body, const QString &name, const QString &settingsKey, Initial initial = Initial::Open);
    // toolTip: lo que no cabe en el titulo (en un movil, el titulo corto)
    void setTitle(const QString &title, const QString &toolTip = QString());
    // a la derecha de la cabecera, en su misma linea (se ve aunque este plegado)
    void addToHeader(QWidget *w);
    // false: siempre abierto y sin cabecera (los ajustes del analizador a lo ancho: solo se pliegan en un movil);
    // true: otra vez plegable, como estaba
    void setFoldable(bool on);

private:
    void setOpen(bool open);

    QToolButton *toggle_;
    QHBoxLayout *header_;
    QWidget *body_;
    QString key_;
    bool open_ = true;
    bool foldable_ = true;
};
