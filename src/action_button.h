#pragma once
#include <QPushButton>
#include <QStringList>

// Las medidas que comparten los botones de la barra lateral (src/nav_bar.cpp) y los de empezar y parar un analisis
inline constexpr int kButtonHeight = 38, kButtonIcon = 20, kButtonRadius = 5;

// Boton de empezar o parar un analisis, a juego con la barra lateral: empezar, relleno como la seccion elegida;
// parar, con borde como el boton de plegar. El texto lo pone quien lo usa (se traduce con los suyos).
class ActionButton : public QPushButton {
    Q_OBJECT
public:
    enum class Action { Start, Stop };
    explicit ActionButton(Action action, QWidget *parent = nullptr);
    void setAction(Action action);
    // los textos que puede llevar: ocupa siempre lo del mas largo, para no cambiar de tamano (y mover lo de al lado)
    void reserveWidthFor(const QStringList &texts);
    QSize sizeHint() const override;

protected:
    void changeEvent(QEvent *e) override;

private:
    void updateIcon();  // del color del texto: cambia con la accion, el tema y si esta activo
    Action action_;
    QStringList texts_;
};
