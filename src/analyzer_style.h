#pragma once
#include <QColor>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QIcon>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

#include "backend.h"  // SpectrumPoint
#include "race_monitor.h"  // kLowSnrDb

// Lo que comparten la ventana del analizador de 5,8 GHz (src/channel_analyzer.cpp) y su historial de carrera
// (src/race_history.cpp): colores por sistema, la chincheta de un canal fijado y cuando un video es flojo. El cursor
// de frecuencia y el medidor de ancho, tambien en la grafica de 2,4 GHz (src/elrs_analyzer.cpp).

// Colores con significado, iguales con cualquier tema (src/theme.h solo cambia fondos y textos). Cada uno, aqui:
// las graficas, las leyendas, las tablas y los avisos que hablan de lo mismo usan el mismo.
// recomendados (franja) y canales fijados, por sistema
inline const QColor kAnalogColour(0x2f, 0x80, 0xed), kHdzColour(0x7b, 0x5c, 0xd6);
// Estado de un canal o de un aviso: limpio / tuyo / bien, algo de interferencia / aviso, ocupado / grave. Por defecto,
// verde, amarillo y rojo; con Ver > Colores para daltonicos (setColourBlind), azul, amarillo y rojo claro. Medido con
// la simulacion de Machado (2009) de protanopia, deuteranopia y tritanopia: la menor diferencia entre dos de los tres
// (CIELAB) pasa de 17 (verde-rojo, deuteranopia) a 44, con el mismo contraste sobre el tema claro y el oscuro
struct StatusColours {
    QColor good, warn, bad;
};
inline const StatusColours kTrafficColours{QColor(0x3aa85a), QColor(0xe0a020), QColor(0xd9483b)};
inline const StatusColours kColourBlindColours{QColor(0x1c9cc4), QColor(0xe8b000), QColor(0xd6404e)};
namespace detail {
inline bool &colourBlindOn() {
    static bool on = false;
    return on;
}
}  // namespace detail
inline bool colourBlind() { return detail::colourBlindOn(); }
// cambia los colores de estado de toda la app; lo ya pintado se refresca con QEvent::PaletteChange
// (MainWindow::setColourBlindColours)
inline void setColourBlind(bool on) { detail::colourBlindOn() = on; }
inline const StatusColours &statusColours() { return colourBlind() ? kColourBlindColours : kTrafficColours; }
inline QColor goodColour() { return statusColours().good; }
inline QColor warnColour() { return statusColours().warn; }
inline QColor badColour() { return statusColours().bad; }
// fondo con texto blanco encima (grabando, sin adaptador): mas oscuro que badColour(), para que se lea
inline const QColor kAlertColour(0xc6, 0x28, 0x28);
// cambios aplicados en el historial de carrera
inline const QColor kInfoColour(0x2f, 0x80, 0xed);
// sin dato o de fondo (sin medir, inicio de carrera)
inline const QColor kNeutralColour(0x80, 0x80, 0x80);
// picos (rafaga mas fuerte reciente), rafagas (WiFi: se pinta translucido), WiFi visto (marca)
inline const QColor kPeakColour(0xe0, 0x70, 0x30), kBurstColour(255, 140, 0), kWifiSeenColour(0xc0, 0x60, 0x00);
// retencion de picos (Max hold): discontinua y de otro tono que el pico reciente, para no confundirlas
inline const QColor kHoldColour(0xc0, 0x40, 0xc0);
// la referencia (Compare) y lo que ha cambiado desde ella
inline const QColor kReferenceColour(0x00, 0xa0, 0x90);
// la barra de barrido (5,8 y 2,4 GHz), siempre azul: el color de resalte del sistema puede ser cualquiera (gris, verde...)
inline const QColor kSweepColour(0x1e, 0x90, 0xff);

inline QColor withAlpha(QColor c, int alpha) {
    c.setAlpha(alpha);
    return c;
}
// seguimiento de carrera: por debajo de esta SNR (dB) el video de un piloto se tiene por flojo
using race::kLowSnrDb;

// Marca de un canal (5,8 GHz y ELRS) segun como esta. Con los colores para daltonicos, tambien con su forma: limpio,
// lleno; algo de interferencia, a medias; ocupado, hueco con un aspa. Asi no depende solo del color
// como va la conexion con RotorHazard: el color de su circulo, en el analizador y en la ventana de mangas
enum class LinkState { Untested, Testing, Connected, Failed };
inline QString dotStyle(LinkState s) {
    const QColor c = s == LinkState::Connected ? goodColour()
                     : s == LinkState::Testing ? warnColour()
                     : s == LinkState::Failed  ? badColour()
                                               : kNeutralColour;
    return QStringLiteral("background:%1; border-radius:6px; min-width:12px; max-width:12px; min-height:12px; "
                          "max-height:12px;")
        .arg(c.name());
}

enum class Mark { Good, Warn, Bad };
inline QColor markColour(Mark m) {
    return m == Mark::Good ? goodColour() : m == Mark::Warn ? warnColour() : badColour();
}
inline void drawMark(QPainter &p, const QRectF &box, Mark m) {
    const QColor c = markColour(m);
    if (!colourBlind() || m == Mark::Good) {
        p.fillRect(box, c);
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(c, 1));
    p.setBrush(Qt::NoBrush);
    const QRectF in = box.adjusted(0.5, 0.5, -0.5, -0.5);  // el borde, dentro de la caja
    p.drawRect(in);
    if (m == Mark::Warn) {
        p.fillRect(QRectF(box.left(), box.center().y(), box.width(), box.height() / 2), c);
    } else {
        p.drawLine(in.topLeft(), in.bottomRight());
        p.drawLine(in.topRight(), in.bottomLeft());
    }
    p.restore();
}

// chincheta de un canal fijado: cabeza redonda y punta en at
inline void drawPin(QPainter &p, QPointF at, const QColor &c) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(c, 1.5));
    p.drawLine(at, at + QPointF(0, -5));
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(at + QPointF(0, -7.5), 3, 3);
    p.restore();
}

// en que linea va cada etiqueta de una fila (desde x, su ancho; en cualquier orden): de izquierda a derecha, cada una
// en la primera linea donde no pisa a la anterior, con 4 px de aire
inline std::vector<int> labelLines(const std::vector<std::pair<double, double>> &spans) {
    constexpr double kGapPx = 4;
    std::vector<size_t> order(spans.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return spans[a].first < spans[b].first; });
    std::vector<int> line(spans.size());
    std::vector<double> ends;  // donde acaba la ultima etiqueta de cada linea
    for (size_t i : order) {
        size_t l = 0;
        while (l < ends.size() && ends[l] + kGapPx > spans[i].first) l++;
        if (l == ends.size()) ends.push_back(0);
        ends[l] = spans[i].first + spans[i].second;
        line[i] = static_cast<int>(l);
    }
    return line;
}

inline QIcon pinIcon(const QColor &c) {
    QPixmap px(12, 12);
    px.fill(Qt::transparent);
    QPainter p(&px);
    drawPin(p, QPointF(6, 11.5), c);
    return QIcon(px);
}

// texto del cursor de frecuencia: "5806 MHz · R5" (channel: el canal que cae ahi; vacio, ninguno) y, si hay un
// bin medido a menos de medio MHz (el mas cercano), "avg 12 dB · peak 20 dB" y, con la retencion de picos (held),
// " · max 32 dB"
inline QStringList freqCursorText(double mhz, const QString &channel, const QVector<SpectrumPoint> &bins,
                                  std::optional<float> held = {}) {
    QStringList t{QStringLiteral("%1 MHz").arg(mhz, 0, 'f', 0) +
                  (channel.isEmpty() ? QString() : QStringLiteral(" \u00b7 ") + channel)};
    const SpectrumPoint *near = nullptr;
    for (const auto &b : bins)
        if (std::abs(b.mhz - mhz) <= 0.5 && (!near || std::abs(b.mhz - mhz) < std::abs(near->mhz - mhz))) near = &b;
    if (near)
        t << QCoreApplication::translate("FreqCursor", "avg %1 dB \u00b7 peak %2 dB")
                 .arg(near->meanDb, 0, 'f', 0)
                 .arg(near->peakDb, 0, 'f', 0);
    if (near && held)
        t.back() += QStringLiteral(" \u00b7 ") +
                    QCoreApplication::translate("FreqCursor", "max %1 dB").arg(*held, 0, 'f', 0);
    return t;
}

// cursor de frecuencia (el raton sobre la grafica): linea punteada en x, de top a bottom, y su texto
// (freqCursorText) en una etiqueta arriba, a su derecha (a su izquierda si no cabe antes de right). Se pinta lo
// ultimo: tapa lo que haya debajo
inline void drawFreqCursor(QPainter &p, const QPalette &pal, double x, double top, double bottom, double right,
                           const QStringList &text) {
    p.save();
    QColor line = pal.color(QPalette::Text);
    line.setAlpha(170);
    p.setPen(QPen(line, 1, Qt::DotLine));
    p.drawLine(QPointF(x, top), QPointF(x, bottom));
    const QFontMetrics fm(p.font());
    double w = 0;
    for (const QString &l : text) w = std::max(w, double(fm.horizontalAdvance(l)));
    w += 8;
    const double h = fm.height() * text.size() + 2;
    const QRectF box(x + 4 + w <= right ? x + 4 : x - 4 - w, top, w, h);
    QColor back = pal.color(QPalette::Base);
    back.setAlpha(230);
    line.setAlpha(110);
    p.setPen(QPen(line, 1));
    p.setBrush(back);
    p.drawRoundedRect(box, 3, 3);
    p.setPen(pal.color(QPalette::Text));
    p.drawText(box.adjusted(4, 1, -4, -1), Qt::AlignLeft | Qt::AlignVCenter, text.join(QLatin1Char('\n')));
    p.restore();
}

// Medidor de ancho (5,8 y 2,4 GHz): cuantos MHz ocupa una senal. Dos puntos sobre la grafica, con dos clics o
// arrastrando; mientras falta el segundo, del primero al raton. Con una medida, un clic la quita y arrastrar hace
// otra. En MHz enteros: la grafica va de 1 en 1 MHz y asi el ancho cuadra con los extremos que se ven
class SpanMeter {
public:
    using Span = std::pair<double, double>;  // de menor a mayor
    // pulsar en mhz (px: su x en la grafica): el primer punto, o el segundo si ya estaba el primero
    void press(double mhz, double px) {
        if (a_ && !b_) {
            b_ = std::round(mhz);
            return;
        }
        const bool replacing = b_.has_value();
        *this = SpanMeter{};
        a_ = std::round(mhz);
        pressPx_ = px;
        replacing_ = replacing;
    }
    // soltar: arrastrando (mas de kDragPx) desde el primer punto, el segundo es donde se suelta; sin arrastrar
    // sobre una medida ya hecha, quitarla
    void release(double mhz, double px) {
        if (pressPx_ && std::abs(px - *pressPx_) > kDragPx) b_ = std::round(mhz);
        else if (replacing_) *this = SpanMeter{};
        pressPx_.reset();
        replacing_ = false;
    }
    // lo medido, hasta el raton (mouseMhz, si esta sobre la grafica) mientras falta el segundo punto
    std::optional<Span> span(std::optional<double> mouseMhz) const {
        if (!a_) return std::nullopt;
        const double b = b_ ? *b_ : mouseMhz ? std::round(*mouseMhz) : *a_;
        return Span{std::min(*a_, b), std::max(*a_, b)};
    }

private:
    static constexpr double kDragPx = 4;  // menos es un clic con la mano temblando
    std::optional<double> a_, b_;         // b_ solo con a_
    std::optional<double> pressPx_;       // donde se puso el primer punto, hasta soltar
    bool replacing_ = false;              // y habia una medida hecha: si no se arrastra, se quita
};

// texto del medidor: "18 MHz" y "5795–5813 MHz"
inline QStringList spanText(double lo, double hi) {
    return {QStringLiteral("%1 MHz").arg(hi - lo, 0, 'f', 0),
            QStringLiteral("%1–%2 MHz").arg(lo, 0, 'f', 0).arg(hi, 0, 'f', 0)};
}

// medidor de ancho: franja entre x0 y x1 (de top a bottom) con sus bordes y su texto (spanText) abajo, centrado
// y sin salirse de left..right; abajo, para no tapar la etiqueta del cursor (arriba)
inline void drawSpan(QPainter &p, const QPalette &pal, double x0, double x1, double top, double bottom, double left,
                     double right, const QStringList &text) {
    p.save();
    // del color del texto: el azul (barrido, recomendados, WiFi a 2,4 GHz) ya dice otras cosas en la grafica
    const QColor c = pal.color(QPalette::Text);
    p.fillRect(QRectF(QPointF(x0, top), QPointF(x1, bottom)), withAlpha(c, 22));
    p.setPen(QPen(withAlpha(c, 200), 1.5));
    p.drawLine(QPointF(x0, top), QPointF(x0, bottom));
    p.drawLine(QPointF(x1, top), QPointF(x1, bottom));
    const QFont f = p.font();
    QFont bf = f;
    bf.setBold(true);
    const QFontMetrics fm(f), bfm(bf);
    const double w = std::max(bfm.horizontalAdvance(text.value(0)), fm.horizontalAdvance(text.value(1))) + 10.0;
    const double h = bfm.height() + fm.height() + 4.0;
    const double cx = std::clamp((x0 + x1) / 2, left + w / 2, right - w / 2);
    const QRectF box(cx - w / 2, bottom - h - 4, w, h);
    p.setPen(QPen(withAlpha(c, 160), 1));
    p.setBrush(withAlpha(pal.color(QPalette::Base), 235));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(pal.color(QPalette::Text));
    p.setFont(bf);
    p.drawText(QRectF(box.left(), box.top() + 2, w, bfm.height()), Qt::AlignHCenter, text.value(0));
    p.setFont(f);
    p.drawText(QRectF(box.left(), box.top() + 2 + bfm.height(), w, fm.height()), Qt::AlignHCenter, text.value(1));
    p.restore();
}
