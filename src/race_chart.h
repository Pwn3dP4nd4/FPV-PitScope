#pragma once
#include <QColor>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVector>

#include "race_record.h"

class QPainter;

// Las graficas de SNR del informe de una carrera (src/race_report.h), descritas una sola vez como una lista de trazos
// (Scene) y sacadas de dos formas: SVG para la pagina web y QPainter para el PDF (src/paper.h). Asi las dos dicen lo
// mismo. Una por piloto, y otra con todos juntos para compararlos; cada una con las claves de su leyenda, solo de lo
// que sale en ella. test/race_report_test.cpp lo prueba, por el informe.
namespace racechart {

// que es cada trazo: su color, su grosor y su clase en el SVG salen de aqui (styleOf, race_chart.cpp)
enum class Ink { Grid, Axis, Name, Threshold, Weak, Gap, Intruder, Snr };

struct Mark {
    enum Shape { Line, Rect, Dot, Text } shape = Line;
    Ink ink = Ink::Grid;
    QVector<QPointF> pts;  // Line: sus puntos; Rect: dos esquinas; Dot, Text: uno
    int pilot = -1;        // Snr: de quien (su color)
    QString text;          // Text; en Snr, el nombre de su piloto (lo que se lee al pasar el raton)
    Qt::AlignmentFlag align = Qt::AlignLeft;  // Text
};

struct Scene {
    QSizeF size;
    QVector<Mark> marks;
    // para leer valores al pasar el raton: donde esta la rejilla, cuantos segundos abarca y hasta que SNR llega
    double left = 0, right = 0, top = 0, bottom = 0, spanS = 0, maxDb = 0;
};

struct Span {
    double fromS = 0, toS = 0;
};
// lo que se dibuja de un piloto
struct Trace {
    int pilot = 0;
    QString name;
    QVector<racerec::Sample> samples;
    QVector<Span> weak;  // sus empeoramientos
    QVector<Span> gaps;  // sus cortes
};
// se le ha medido la SNR alguna vez (si no, no hay nada que dibujar)
bool measured(const QVector<racerec::Sample> &samples);

// la escala, la misma en todas las graficas de una carrera, para compararlas de un vistazo
struct Scale {
    double spanS = 1, maxDb = 50;
};
Scale scaleOf(const QVector<Trace> &traces, double spanS);

// una clave de la leyenda: su muestra (dibujada con la misma tinta que en la grafica) y que es
struct Key {
    Scene swatch;
    QString text;
    int pilot = -1;  // de quien es la linea, en la de todos
};
struct Chart {
    Scene scene;
    QVector<Key> legend;
};
Chart pilotChart(const Trace &t, const Scale &s, double width);
// las lineas de todos, cada una con su color y su nombre al final
Chart raceChart(const QVector<Trace> &traces, const Scale &s, double width);

// el color de un piloto: el mismo en la de todos, en la suya y en las tablas
QColor pilotColour(int pilot);
Scene pilotSwatch(int pilot);

// cls: la clase del <svg>; label: lo que lee un lector de pantalla
QString svg(const Scene &s, const QString &cls, const QString &label = QString());
void paint(QPainter *p, const Scene &s);

}  // namespace racechart
