#include "race_chart.h"

#include <QCoreApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace racechart {

namespace {
struct T {
    Q_DECLARE_TR_FUNCTIONS(RaceReport)
};

constexpr int kFontPx = 11;
constexpr double kDotR = 3.5;

struct Style {
    const char *cls;
    QColor stroke, fill;  // sin valor: sin borde / sin relleno
    double width = 1;
    bool dashed = false;
};

// 8 colores que se distinguen tambien con daltonismo entre vecinos (comprobado con el validador de la paleta: CVD
// 11,8 y vision normal 20,5 en el peor par). Del noveno piloto en adelante se repiten, a trazos (dashedPilot)
const char *const kPilots[] = {"#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"};
constexpr int kPilotColours = int(std::size(kPilots));
bool dashedPilot(int pilot) { return pilot >= kPilotColours; }

Style styleOf(const Mark &m) {
    switch (m.ink) {
    case Ink::Grid: return {"grid", QColor(0xe6, 0xe8, 0xeb), {}};
    case Ink::Axis: return {"axis", {}, QColor(0x63, 0x6c, 0x76)};
    case Ink::Name: return {"name", {}, QColor(0x1f, 0x23, 0x28), 3};  // width: su cerco blanco
    // ni rojo ni ningun otro color de piloto: es de la grafica, no de nadie
    case Ink::Threshold: return {"thr", QColor(0x44, 0x4c, 0x56), {}, 1.2, true};
    case Ink::Weak: return {"weak", {}, QColor(0xfb, 0xd9, 0xd5)};
    case Ink::Gap: return {"gap", {}, QColor(0xd8, 0xdc, 0xe1)};
    case Ink::Intruder: return {"intr", QColor(0x1f, 0x23, 0x28), QColor(0xff, 0xc1, 0x07), 1.2};
    case Ink::Snr: break;
    }
    return {"snr", pilotColour(m.pilot), {}, 2, dashedPilot(m.pilot)};
}

QString num(double v) { return QString::number(v, 'f', 1); }  // con punto: es SVG, no texto para leer

// ---- donde cae cada cosa ----
struct Geometry {
    static constexpr double kLeft = 34, kTop = 20, kBottom = 34;
    Scale scale;
    double w = 900, h = 170, right = 14;
    double x(double s) const { return kLeft + (w - kLeft - right) * std::clamp(s / scale.spanS, 0.0, 1.0); }
    double y(double db) const { return kTop + (h - kTop - kBottom) * (1 - std::clamp(db / scale.maxDb, 0.0, 1.0)); }
    double bottom() const { return h - kBottom; }
};

Mark text(Ink ink, QPointF at, const QString &t, Qt::AlignmentFlag align) {
    return Mark{Mark::Text, ink, {at}, -1, t, align};
}

Scene emptyScene(const Geometry &g) {
    return Scene{QSizeF(g.w, g.h), {}, g.x(0), g.x(g.scale.spanS), g.y(g.scale.maxDb), g.bottom(), g.scale.spanS,
                 g.scale.maxDb};
}

// las rayas cada 10 dB, el tiempo desde la salida (unas 8 marcas), que mide cada eje y el umbral de video flojo
void drawAxes(Scene &s, const Geometry &g) {
    for (int db = 0; db <= g.scale.maxDb; db += 10) {
        s.marks << Mark{Mark::Line, Ink::Grid, {{g.x(0), g.y(db)}, {g.x(g.scale.spanS), g.y(db)}}};
        s.marks << text(Ink::Axis, {g.x(0) - 5, g.y(db) + 4}, QString::number(db), Qt::AlignRight);
    }
    double step = 7200;
    for (double st : {15, 30, 60, 120, 300, 600, 900, 1800, 3600})
        if (g.scale.spanS / st <= 8) {
            step = st;
            break;
        }
    for (double t = 0; t <= g.scale.spanS + 0.5; t += step)
        s.marks << text(Ink::Axis, {g.x(t), g.h - 19}, racerec::raceTime(t), Qt::AlignHCenter);
    s.marks << text(Ink::Axis, {2, 11}, T::tr("SNR (dB)"), Qt::AlignLeft);
    s.marks << text(Ink::Axis, {(g.x(0) + g.x(g.scale.spanS)) / 2, g.h - 4}, T::tr("time from the start"),
                    Qt::AlignHCenter);
    const double low = g.y(race::kLowSnrDb);
    s.marks << Mark{Mark::Line, Ink::Threshold, {{g.x(0), low}, {g.x(g.scale.spanS), low}}};
}

void drawSpans(Scene &s, const Geometry &g, Ink ink, const QVector<Span> &spans) {
    for (const Span &x : spans)
        s.marks << Mark{Mark::Rect, ink, {{g.x(x.fromS), double(Geometry::kTop)},
                                          {std::max(g.x(x.fromS) + 1, g.x(x.toS)), g.bottom()}}};
}

// la SNR de cada barrido en que se midio, partida donde no se le ve
void drawSnr(Scene &s, const Geometry &g, const Trace &t) {
    Mark line{Mark::Line, Ink::Snr, {}, t.pilot, t.name};
    const auto flush = [&] {
        // una sola medida entre dos cortes: un punto (una linea de un punto no se ve)
        if (line.pts.size() == 1) line.pts << line.pts[0] + QPointF(0.1, 0);
        if (!line.pts.isEmpty()) s.marks << line;
        line.pts.clear();
    };
    for (const racerec::Sample &x : t.samples) {
        if (!x.seen) flush();
        else if (x.measured) line.pts << QPointF(g.x(x.raceS), g.y(x.snr));
    }
    flush();
}

bool hasIntruder(const Trace &t) {
    return std::any_of(t.samples.begin(), t.samples.end(),
                       [](const racerec::Sample &x) { return x.seen && x.measured && x.intruder; });
}

void drawIntruders(Scene &s, const Geometry &g, const Trace &t) {
    for (const racerec::Sample &x : t.samples)
        if (x.seen && x.measured && x.intruder)
            s.marks << Mark{Mark::Dot, Ink::Intruder, {{g.x(x.raceS), g.y(x.snr)}}};
}

QFont chartFont() {
    QFont f(QStringLiteral("Segoe UI"));
    f.setStyleHint(QFont::SansSerif);
    f.setPixelSize(kFontPx);
    return f;
}

// el nombre de cada uno, junto al final de su linea; si varias acaban juntas, uno debajo de otro
void drawNames(Scene &s, const Geometry &g, const QVector<Trace> &traces) {
    constexpr double kRow = 13;
    struct Name {
        double x, y;
        QString text;
    };
    QVector<Name> names;
    const QFontMetricsF fm(chartFont());
    for (const Trace &t : traces)
        for (auto it = t.samples.rbegin(); it != t.samples.rend(); ++it)
            if (it->seen && it->measured) {
                names << Name{g.x(it->raceS) + 6, g.y(it->snr), fm.elidedText(t.name, Qt::ElideRight, g.right - 10)};
                break;
            }
    std::stable_sort(names.begin(), names.end(), [](const Name &a, const Name &b) { return a.y < b.y; });
    for (int i = 1; i < names.size(); i++) names[i].y = std::max(names[i].y, names[i - 1].y + kRow);
    // si el ultimo se sale por abajo, hacia arriba
    for (int i = int(names.size()) - 1; i >= 0; i--)
        names[i].y = std::min(names[i].y, i == names.size() - 1 ? g.bottom() : names[i + 1].y - kRow);
    for (const Name &n : names) s.marks << text(Ink::Name, {n.x, n.y + 4}, n.text, Qt::AlignLeft);
}

// ---- leyenda ----
constexpr QSizeF kSwatch(22, 12);

Key keyOf(Mark m, const QString &text) {
    const double mid = kSwatch.height() / 2;
    if (m.shape == Mark::Line) m.pts = {{1, mid}, {kSwatch.width() - 1, mid}};
    if (m.shape == Mark::Rect) m.pts = {{1, 0}, {kSwatch.width() - 1, kSwatch.height()}};
    if (m.shape == Mark::Dot) m.pts = {{kSwatch.width() / 2, mid}};
    Scene s;
    s.size = kSwatch;
    s.marks << m;
    return Key{s, text, m.pilot};
}

Key thresholdKey() {
    return keyOf(Mark{Mark::Line, Ink::Threshold, {}},
                 T::tr("weak video below this line (%1 dB)").arg(race::kLowSnrDb, 0, 'f', 0));
}
}  // namespace

QColor pilotColour(int pilot) { return QColor(QLatin1String(kPilots[std::max(0, pilot) % kPilotColours])); }

Scene pilotSwatch(int pilot) { return keyOf(Mark{Mark::Line, Ink::Snr, {}, pilot}, {}).swatch; }

bool measured(const QVector<racerec::Sample> &samples) {
    return std::any_of(samples.begin(), samples.end(), [](const auto &x) { return x.seen && x.measured; });
}

Scale scaleOf(const QVector<Trace> &traces, double spanS) {
    Scale s;
    s.spanS = std::max(1.0, spanS);
    for (const Trace &t : traces)
        for (const auto &x : t.samples)
            if (x.measured) s.maxDb = std::max(s.maxDb, std::ceil(double(x.snr) / 10) * 10);
    return s;
}

Chart pilotChart(const Trace &t, const Scale &scale, double width) {
    Geometry g;
    g.scale = scale;
    g.w = width;
    Chart c{emptyScene(g), {}};
    drawSpans(c.scene, g, Ink::Weak, t.weak);
    drawSpans(c.scene, g, Ink::Gap, t.gaps);
    drawAxes(c.scene, g);
    drawSnr(c.scene, g, t);
    drawIntruders(c.scene, g, t);
    c.legend << keyOf(Mark{Mark::Line, Ink::Snr, {}, t.pilot}, T::tr("SNR at each sweep")) << thresholdKey();
    if (!t.weak.isEmpty()) c.legend << keyOf(Mark{Mark::Rect, Ink::Weak, {}}, T::tr("weak video"));
    if (!t.gaps.isEmpty()) c.legend << keyOf(Mark{Mark::Rect, Ink::Gap, {}}, T::tr("pilot not seen"));
    if (hasIntruder(t)) c.legend << keyOf(Mark{Mark::Dot, Ink::Intruder, {}}, T::tr("someone else on its channel"));
    return c;
}

Chart raceChart(const QVector<Trace> &traces, const Scale &scale, double width) {
    Geometry g;
    g.scale = scale;
    g.w = width;
    g.h = 280;
    g.right = 110;  // los nombres
    Chart c{emptyScene(g), {}};
    drawAxes(c.scene, g);
    for (const Trace &t : traces) {
        drawSnr(c.scene, g, t);
        c.legend << keyOf(Mark{Mark::Line, Ink::Snr, {}, t.pilot}, t.name);
    }
    drawNames(c.scene, g, traces);
    c.legend << thresholdKey();
    return c;
}

// ---- salidas ----
QString svg(const Scene &s, const QString &cls, const QString &label) {
    QString h = QStringLiteral("<svg class=\"%1\" viewBox=\"0 0 %2 %3\"").arg(cls).arg(s.size.width()).arg(s.size.height());
    if (s.spanS > 0)
        h += QStringLiteral(" data-l=\"%1\" data-r=\"%2\" data-t=\"%3\" data-b=\"%4\" data-span=\"%5\" data-max=\"%6\"")
                 .arg(num(s.left), num(s.right), num(s.top), num(s.bottom), num(s.spanS), num(s.maxDb));
    h += label.isEmpty() ? QStringLiteral(" aria-hidden=\"true\">")
                         : QStringLiteral(" role=\"img\" aria-label=\"%1\">").arg(label.toHtmlEscaped());
    for (const Mark &m : s.marks) {
        const Style st = styleOf(m);
        QString look = QStringLiteral(" class=\"%1\" fill=\"%2\"")
                           .arg(QLatin1String(st.cls), st.fill.isValid() ? st.fill.name() : QStringLiteral("none"));
        if (st.stroke.isValid())
            look += QStringLiteral(" stroke=\"%1\" stroke-width=\"%2\"").arg(st.stroke.name(), num(st.width));
        if (st.dashed) look += QStringLiteral(" stroke-dasharray=\"5 4\"");
        const QPointF a = m.pts.value(0), b = m.pts.value(1);
        switch (m.shape) {
        case Mark::Line: {
            QString pts;
            for (const QPointF &p : m.pts) pts += num(p.x()) + QLatin1Char(',') + num(p.y()) + QLatin1Char(' ');
            if (m.ink == Ink::Snr)
                look += QStringLiteral(" data-pilot=\"%1\" data-name=\"%2\"").arg(m.pilot).arg(m.text.toHtmlEscaped());
            h += QStringLiteral("<polyline%1 stroke-linecap=\"round\" stroke-linejoin=\"round\" points=\"%2\"/>")
                     .arg(look, pts.trimmed());
            break;
        }
        case Mark::Rect:
            h += QStringLiteral("<rect%1 x=\"%2\" y=\"%3\" width=\"%4\" height=\"%5\"/>")
                     .arg(look, num(a.x()), num(a.y()), num(b.x() - a.x()), num(b.y() - a.y()));
            break;
        case Mark::Dot:
            h += QStringLiteral("<circle%1 cx=\"%2\" cy=\"%3\" r=\"%4\"/>").arg(look, num(a.x()), num(a.y()), num(kDotR));
            break;
        case Mark::Text:
            // un cerco blanco: un nombre puede caer encima de la linea de otro
            if (m.ink == Ink::Name)
                look += QStringLiteral(" stroke=\"#fff\" stroke-width=\"%1\" paint-order=\"stroke\"").arg(num(st.width));
            h += QStringLiteral("<text%1 x=\"%2\" y=\"%3\" text-anchor=\"%4\">%5</text>")
                     .arg(look, num(a.x()), num(a.y()),
                          QLatin1String(m.align == Qt::AlignRight ? "end" : m.align == Qt::AlignHCenter ? "middle" : "start"),
                          m.text.toHtmlEscaped());
            break;
        }
    }
    return h + QStringLiteral("</svg>");
}

void paint(QPainter *p, const Scene &s) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setFont(chartFont());
    const QFontMetricsF fm(chartFont());
    for (const Mark &m : s.marks) {
        const Style st = styleOf(m);
        QPen pen(Qt::NoPen);
        if (st.stroke.isValid()) {
            pen = QPen(st.stroke, st.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            if (st.dashed) pen.setDashPattern({5 / st.width, 4 / st.width});  // en anchos de linea
        }
        p->setPen(pen);
        p->setBrush(st.fill.isValid() ? QBrush(st.fill) : QBrush(Qt::NoBrush));
        switch (m.shape) {
        case Mark::Line: p->drawPolyline(m.pts.constData(), int(m.pts.size())); break;
        case Mark::Rect: p->drawRect(QRectF(m.pts.value(0), m.pts.value(1))); break;
        case Mark::Dot: p->drawEllipse(m.pts.value(0), kDotR, kDotR); break;
        case Mark::Text: {
            const double w = fm.horizontalAdvance(m.text);
            const double dx = m.align == Qt::AlignRight ? w : m.align == Qt::AlignHCenter ? w / 2 : 0;
            const QPointF at = m.pts.value(0) - QPointF(dx, 0);
            if (m.ink == Ink::Name) {
                QPainterPath halo;
                halo.addText(at, p->font(), m.text);
                p->strokePath(halo, QPen(Qt::white, st.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            }
            p->setPen(st.fill);
            p->drawText(at, m.text);
            break;
        }
        }
    }
    p->restore();
}

}  // namespace racechart
