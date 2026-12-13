#pragma once
#include <QKeySequence>
#include <QPushButton>
#include <QStringList>
#include <QToolButton>

class QMenu;
class QAbstractButton;

// Las medidas que comparten los botones de la barra lateral (src/nav_bar.cpp) y los de empezar y parar un analisis
inline constexpr int kButtonHeight = 38, kButtonIcon = 20, kButtonRadius = 5;
// los finos, dentro de una pestana (la carrera): de la altura de una fila de controles, para no pesar tanto como el
// de empezar el analisis
inline constexpr int kSlimButtonHeight = 28, kSlimButtonIcon = 14;

// Una tecla que pulsa el boton b, solo mientras se ve y esta activo: con el boton de otra seccion, escondido, la misma
// tecla es para el que se ve. Un QShortcut hijo del boton, no setShortcut: QAbstractButton::setText lo borra (lo cambia
// por el de su "&"). Devuelve la tecla escrita como en el sistema, para la ayuda del boton
QString pressWith(QAbstractButton *b, const QKeySequence &key);
// empezar o parar el analisis de la seccion que se ve (ChannelAnalyzer, ElrsAnalyzer)
inline constexpr auto kStartStopKey = Qt::Key_F5;

// Boton de empezar o parar un analisis, a juego con la barra lateral: empezar, relleno como la seccion elegida;
// parar, con borde como el boton de plegar. El texto lo pone quien lo usa (se traduce con los suyos).
class ActionButton : public QPushButton {
    Q_OBJECT
public:
    enum class Action { Start, Stop };
    enum class Size { Normal, Slim };
    explicit ActionButton(Action action, Size size = Size::Normal, QWidget *parent = nullptr);
    void setAction(Action action);
    Action action() const { return action_; }
    // pegado por la derecha a su desplegable (ActionMenuButton): sin esquinas redondeadas por ese lado
    void setJoinedRight(bool joined);
    // los textos que puede llevar: ocupa siempre lo del mas largo, para no cambiar de tamano (y mover lo de al lado)
    void reserveWidthFor(const QStringList &texts);
    QSize sizeHint() const override;

signals:
    void lookChanged();  // otra accion, o activo/apagado: su desplegable se pinta igual

protected:
    void changeEvent(QEvent *e) override;

private:
    void updateIcon();  // del color del texto: cambia con la accion, el tema y si esta activo
    Action action_;
    bool joined_ = false;
    QStringList texts_;
};

// La flecha de un ActionButton con opciones (como empieza, etc.): pegada a su derecha, de su alto y su color
class ActionMenuButton : public QToolButton {
    Q_OBJECT
public:
    ActionMenuButton(ActionButton *main, QMenu *menu, QWidget *parent = nullptr);

protected:
    void changeEvent(QEvent *e) override;

private:
    void restyle();
    ActionButton *main_;
};
