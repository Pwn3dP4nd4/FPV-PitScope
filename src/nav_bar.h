#pragma once
#include <QWidget>

#include <array>
#include <optional>

#include "screen_shape.h"

class QBoxLayout;
class QLabel;
class QSpacerItem;
class QToolButton;

// Las secciones de la ventana principal, en el orden de la barra (y de las paginas de la ventana).
enum class Section { Channels, Elrs, Video };
inline constexpr int kSections = 3;

// Barra lateral de la ventana principal: un boton por seccion, en grupos, y abajo "Conectado" si hay adaptador (si
// no, lo avisa la ventana, arriba). Se pliega a solo iconos (con el nombre en la ayuda) y lo recuerda en el .ini.
// Solo muestra y avisa: la pagina la cambia la ventana. objectName de los botones, para las pruebas: "nav:video", "nav:channels", "nav:elrs" y "navToggle".
class NavBar : public QWidget {
    Q_OBJECT
public:
    explicit NavBar(QWidget *parent = nullptr);
    void setCurrent(Section s);
    void setMeasuring(std::optional<Section> s);  // la que tiene el barrido (solo puede una): con un punto verde
    void setAdapterOpen(bool open);
    void hideSection(Section s);  // la que no se puede usar con estas radios (sin RTL8812BU: ELRS)
    // Movil en vertical: las secciones en fila, para ponerla abajo a todo el ancho (la ventana la mueve). En
    // horizontal: en columna, estrecha, con el nombre debajo del icono (no hay ayuda al pasar el dedo), sin plegar ni
    // titulos de grupo. En un ordenador, en columna y como la tenia el usuario (plegada o no)
    void setShape(ScreenShape s);

signals:
    void chosen(Section s);
    void radiosAsked(const QPoint &at);  // el menu de los receptores, en ese punto de la pantalla

protected:
    void changeEvent(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    QToolButton *button(Section s) const { return buttons_[size_t(s)]; }
    void setCollapsed(bool on);
    void fitRail();
    static QString twoLines(QString name);
    void retranslate();
    void updateTips();
    void updateIcons();

    QBoxLayout *layout_;
    int stretchAt_ = 0;  // el indice del hueco en layout_
    QSpacerItem *toggleGap_;  // debajo del boton de plegar (la raya)
    // Los receptores son de todas las secciones: con alguno conectado, el enchufe en verde. Abre un menu (la ventana)
    // para conectar o desconectar cada uno: en un movil esta al lado de Video y un toque sin querer no corta la medida
    QToolButton *radios_ = nullptr;
    QToolButton *toggle_;
    std::array<QToolButton *, kSections> buttons_{};
    std::array<QString, kSections> shortNames_;  // en fila, en un movil: los tres enteros en 375 px
    std::array<QString, kSections> names_;  // el de cada seccion, traducido (en los botones, en una o dos lineas)
    std::array<QString, kSections> keys_;  // la tecla de cada seccion (Ctrl+1...), escrita para su ayuda
    QLabel *analyseTitle_, *receiveTitle_;
    std::optional<Section> measuring_;
    bool collapsed_ = false, adapterOpen_ = false;
    ScreenShape shape_ = ScreenShape::Desktop;
    bool desktop() const { return shape_ == ScreenShape::Desktop; }
};
