#pragma once
#include <QColor>
#include <QIcon>

// Iconos de linea de la ventana principal (botones y barra lateral), dibujados con QPainter en el color que se pida (el del
// texto del boton): siguen al tema sin depender de Qt SVG ni de los iconos del estilo (los de Fusion para
// reproducir son negros y no se ven en el tema oscuro).
namespace icons {

// PopOut / PopIn: sacar a una ventana aparte / devolver a su sitio (el Historial de carrera); Gear: ajustes;
// Hold: retener maximos (un pico y, encima, su maximo discontinuo, como en la grafica); Save: exportar a un fichero;
// Heat: termometro (el VTX puede haberse calentado); Clear: una flecha en circulo, limpiar las graficas y volver a
// barrer; FullScreen / ExitFullScreen: cuatro esquinas hacia fuera / hacia dentro (pantalla completa, como en YouTube);
// Folder: una carpeta abierta, abrir lo ya guardado; Compare: un pico y el de antes, en trazos
enum class Kind {
    Plug, Scan, Play, Stop, Camera, Record, Wave, Collapse, Expand, Video, Bars, Antenna, PopOut, PopIn, Gear, Down,
    Legend, Hold, Save, Heat, Clear, FullScreen, ExitFullScreen, Folder, Edit, Compare
};

QIcon make(Kind k, const QColor &colour);
// Para un boton que se queda pulsado: de colour apagado y de onColour encendido (sobre el fondo de resalte)
QIcon make(Kind k, const QColor &colour, const QColor &onColour);
// El mismo icono con un punto de ese color arriba a la derecha (en marcha)
QIcon withDot(const QIcon &icon, const QColor &colour);

}  // namespace icons
