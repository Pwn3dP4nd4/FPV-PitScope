#include "icons.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace icons {

namespace {
constexpr int kSizes[] = {16, 20, 24, 32, 48};

// Cada icono, en una rejilla de 24 x 24 (se escala al tamano pedido), con trazo de 2.
void plug(QPainter &p) {  // conector: cuerpo, dos patas y el cable
    p.drawRoundedRect(QRectF(7, 8, 10, 8), 2, 2);
    p.drawLine(QPointF(10, 4), QPointF(10, 8));
    p.drawLine(QPointF(14, 4), QPointF(14, 8));
    p.drawLine(QPointF(12, 16), QPointF(12, 21));
}

void scan(QPainter &p) {  // radar: dos arcos, el centro y el haz
    p.drawArc(QRectF(3, 3, 18, 18), 30 * 16, 300 * 16);
    p.drawArc(QRectF(8, 8, 8, 8), 30 * 16, 300 * 16);
    p.drawLine(QPointF(12, 12), QPointF(20, 7));
    p.setBrush(p.pen().color());
    p.drawEllipse(QPointF(12, 12), 1.2, 1.2);
}

void play(QPainter &p) {
    p.setBrush(p.pen().color());
    p.drawPolygon(QPolygonF{QPointF(8.5, 6.5), QPointF(17.5, 12), QPointF(8.5, 17.5)});
}

void stop(QPainter &p) {
    p.setBrush(p.pen().color());
    p.drawRoundedRect(QRectF(7.5, 7.5, 9, 9), 1, 1);
}

void camera(QPainter &p) {  // cuerpo, visor y objetivo
    QPainterPath body;
    body.addRoundedRect(QRectF(3, 7, 18, 13), 3, 3);
    p.drawPath(body);
    p.drawLine(QPointF(9, 7), QPointF(10.5, 4.5));
    p.drawLine(QPointF(10.5, 4.5), QPointF(13.5, 4.5));
    p.drawLine(QPointF(13.5, 4.5), QPointF(15, 7));
    p.drawEllipse(QPointF(12, 13.5), 3.5, 3.5);
}

void record(QPainter &p) {
    p.setBrush(p.pen().color());
    p.drawEllipse(QPointF(12, 12), 6, 6);
}

void wave(QPainter &p) {  // senal en bruto (IQ): una onda
    QPainterPath w;
    w.moveTo(2, 12);
    w.cubicTo(5, 2, 8, 2, 10, 12);
    w.cubicTo(12, 22, 15, 22, 17, 12);
    w.cubicTo(18.5, 6, 20.5, 6, 22, 12);
    p.drawPath(w);
}

void chevrons(QPainter &p, int dir) {  // dos flechas: -1 a la izquierda (plegar), 1 a la derecha (desplegar)
    for (const double x : {8.5, 15.5})
        p.drawPolyline(QPolygonF{QPointF(x - 2.5 * dir, 6), QPointF(x + 2.5 * dir, 12), QPointF(x - 2.5 * dir, 18)});
}

void down(QPainter &p) {  // flecha abajo: abre un desplegable
    p.drawPolyline(QPolygonF{QPointF(7, 10), QPointF(12, 15), QPointF(17, 10)});
}

void video(QPainter &p) {  // camara de video: cuerpo y visor
    p.drawRoundedRect(QRectF(2, 6, 13, 12), 2, 2);
    p.drawPolygon(QPolygonF{QPointF(15, 11), QPointF(22, 7), QPointF(22, 17), QPointF(15, 13)});
}

void bars(QPainter &p) {  // espectro: barras
    p.drawLine(QPointF(4, 20), QPointF(4, 14));
    p.drawLine(QPointF(9, 20), QPointF(9, 5));
    p.drawLine(QPointF(14, 20), QPointF(14, 10));
    p.drawLine(QPointF(19, 20), QPointF(19, 16));
}

void antenna(QPainter &p) {  // mastil y dos ondas a cada lado
    p.drawLine(QPointF(12, 11), QPointF(12, 21));
    p.drawEllipse(QPointF(12, 9), 1.5, 1.5);
    for (const double r : {5.0, 9.0}) {
        const QRectF box(12 - r, 9 - r, 2 * r, 2 * r);
        p.drawArc(box, -40 * 16, 80 * 16);
        p.drawArc(box, 140 * 16, 80 * 16);
    }
}

// una ventana (abierta por arriba a la derecha) y una flecha hacia fuera (out) o hacia dentro
void pop(QPainter &p, bool out) {
    QPainterPath frame;
    frame.moveTo(11, 5);
    frame.lineTo(5, 5);
    frame.lineTo(5, 19);
    frame.lineTo(19, 19);
    frame.lineTo(19, 13);
    p.drawPath(frame);
    const QPointF tip = out ? QPointF(20, 4) : QPointF(11, 13), tail = out ? QPointF(11, 13) : QPointF(20, 4);
    p.drawLine(tail, tip);
    const double d = out ? -5 : 5;  // las dos alas de la punta
    p.drawLine(tip, tip + QPointF(d, 0));
    p.drawLine(tip, tip + QPointF(0, -d));
}

void gear(QPainter &p) {  // rueda dentada: 8 dientes, el aro y el agujero
    for (int i = 0; i < 8; i++) {
        p.save();
        p.translate(12, 12);
        p.rotate(i * 45);
        p.drawLine(QPointF(0, -6.5), QPointF(0, -9.5));
        p.restore();
    }
    p.drawEllipse(QPointF(12, 12), 6.5, 6.5);
    p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
}

void legend(QPainter &p) {  // leyenda: tres muestras, cada una con su linea de texto
    for (double y : {6.0, 12.0, 18.0}) {
        p.save();
        p.setBrush(p.pen().color());
        p.drawRect(QRectF(3.5, y - 1.5, 3, 3));
        p.restore();
        p.drawLine(QPointF(10, y), QPointF(20.5, y));
    }
}

void hold(QPainter &p) {  // un pico y, encima, el maximo retenido en trazos (la linea discontinua de la grafica)
    p.drawPolyline(QPolygonF{QPointF(2.5, 20), QPointF(8, 20), QPointF(12, 10), QPointF(16, 20), QPointF(21.5, 20)});
    for (double x : {3.0, 9.5, 16.0}) p.drawLine(QPointF(x, 5), QPointF(x + 4, 5));
}

void save(QPainter &p) {  // una flecha que baja a una bandeja: guardar en un fichero
    p.drawLine(QPointF(12, 3.5), QPointF(12, 14.5));
    p.drawPolyline(QPolygonF{QPointF(7.5, 10), QPointF(12, 14.5), QPointF(16.5, 10)});
    p.drawPolyline(QPolygonF{QPointF(4, 15), QPointF(4, 20), QPointF(20, 20), QPointF(20, 15)});
}

void heat(QPainter &p) {  // termometro: tubo y bulbo, lleno hasta arriba, con tres marcas al lado
    QPainterPath glass;
    glass.addRoundedRect(QRectF(7.5, 2.5, 5, 14), 2.5, 2.5);
    glass.addEllipse(QPointF(10, 17.5), 4, 4);
    p.drawPath(glass.simplified());
    p.drawLine(QPointF(10, 7), QPointF(10, 16));
    p.setBrush(p.pen().color());
    p.drawEllipse(QPointF(10, 17.5), 1.8, 1.8);
    for (double y : {5.0, 9.0, 13.0}) p.drawLine(QPointF(16, y), QPointF(19, y));
}

// una goma de borrar inclinada sobre su linea: borrar lo medido (una flecha en circulo parecia recargar)
void clear(QPainter &p) {
    p.drawPolygon(QPolygonF{QPointF(14, 3.5), QPointF(20.5, 10), QPointF(11, 19.5), QPointF(7.5, 19.5),
                            QPointF(3.5, 15.5), QPointF(3.5, 14)});
    p.drawLine(QPointF(8.5, 9), QPointF(15, 15.5));  // donde acaba la funda
    p.drawLine(QPointF(11, 19.5), QPointF(20.5, 19.5));
}

// cuatro esquinas: hacia fuera (out, poner pantalla completa) o con la punta hacia el centro (salir)
void fullScreen(QPainter &p, bool out) {
    for (const QPointF dir : {QPointF(-1, -1), QPointF(1, -1), QPointF(1, 1), QPointF(-1, 1)}) {
        const QPointF corner = QPointF(12, 12) + dir * (out ? 8 : 3);  // la punta de la esquina
        const double arm = out ? -5 : 5;  // sus dos brazos: hacia el centro o hacia fuera
        p.drawPolyline(QPolygonF{corner + QPointF(0, dir.y() * arm), corner, corner + QPointF(dir.x() * arm, 0)});
    }
}

void folder(QPainter &p) {  // una carpeta abierta: abrir lo ya guardado
    p.drawPolyline(QPolygonF{QPointF(4, 18), QPointF(4, 5.5), QPointF(9.5, 5.5), QPointF(11.5, 8), QPointF(18, 8),
                             QPointF(18, 10.5)});
    p.drawPolygon(QPolygonF{QPointF(4, 18.5), QPointF(7, 11), QPointF(21, 11), QPointF(18, 18.5)});
}

void edit(QPainter &p) {  // un lapiz con la punta abajo a la izquierda: editar
    p.drawPolygon(QPolygonF{QPointF(4, 20), QPointF(5.2, 15), QPointF(16, 4.2), QPointF(19.8, 8), QPointF(9, 18.8)});
    p.drawLine(QPointF(13.2, 7), QPointF(17, 10.8));  // donde empieza la goma
}

void share(QPainter &p) {  // un punto unido a otros dos: compartir
    const QPointF from(6.5, 12), up(17.5, 5.5), down(17.5, 18.5);
    p.drawLine(from, up);
    p.drawLine(from, down);
    p.setBrush(p.pen().color());
    for (const QPointF &c : {from, up, down}) p.drawEllipse(c, 2.2, 2.2);
}

QPixmap draw(Kind k, const QColor &colour, int size) {
    QPixmap px(size, size);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    p.setPen(QPen(colour, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    switch (k) {
    case Kind::Plug: plug(p); break;
    case Kind::Scan: scan(p); break;
    case Kind::Play: play(p); break;
    case Kind::Stop: stop(p); break;
    case Kind::Camera: camera(p); break;
    case Kind::Record: record(p); break;
    case Kind::Wave: wave(p); break;
    case Kind::Collapse: chevrons(p, -1); break;
    case Kind::Expand: chevrons(p, 1); break;
    case Kind::Video: video(p); break;
    case Kind::Bars: bars(p); break;
    case Kind::Antenna: antenna(p); break;
    case Kind::PopOut: pop(p, true); break;
    case Kind::PopIn: pop(p, false); break;
    case Kind::Gear: gear(p); break;
    case Kind::Down: down(p); break;
    case Kind::Legend: legend(p); break;
    case Kind::Hold: hold(p); break;
    case Kind::Save: save(p); break;
    case Kind::FullScreen: fullScreen(p, true); break;
    case Kind::ExitFullScreen: fullScreen(p, false); break;
    case Kind::Heat: heat(p); break;
    case Kind::Clear: clear(p); break;
    case Kind::Folder: folder(p); break;
    case Kind::Edit: edit(p); break;
    case Kind::Share: share(p); break;
    }
    return px;
}
}  // namespace

QIcon make(Kind k, const QColor &colour) {
    // apagado, a un tercio: el gris que le saca el estilo a un icono de linea apenas cambiaba, y en pantalla estrecha
    // (solo el icono) un boton apagado parecia roto
    QColor off = colour;
    off.setAlphaF(colour.alphaF() / 3);
    QIcon icon;
    for (int s : kSizes) {
        icon.addPixmap(draw(k, colour, s));
        icon.addPixmap(draw(k, off, s), QIcon::Disabled);
    }
    return icon;
}

QIcon make(Kind k, const QColor &colour, const QColor &onColour) {
    QIcon icon = make(k, colour);
    for (int s : kSizes) icon.addPixmap(draw(k, onColour, s), QIcon::Normal, QIcon::On);
    return icon;
}

QIcon withDot(const QIcon &icon, const QColor &colour) {
    QIcon out;
    for (int s : kSizes) {
        QPixmap px = icon.pixmap(QSize(s, s), 1.0);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::white, s / 24.0));
        p.setBrush(colour);
        p.drawEllipse(QPointF(s * 0.8, s * 0.2), s * 0.18, s * 0.18);
        p.end();
        out.addPixmap(px);
    }
    return out;
}

}  // namespace icons
