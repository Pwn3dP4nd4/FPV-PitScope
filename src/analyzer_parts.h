#pragma once
// Lo que comparten las partes del analizador de 5,8 GHz: la grafica (spectrum_view.cpp) y ChannelAnalyzer
// (channel_analyzer.cpp, _build, _pins y _race)
#include <QColor>
#include <QLineEdit>
#include <QPainter>
#include <QSpinBox>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <vector>

#include "action_button.h"  // kButtonRadius
#include "analyzer_style.h"
#include "backend.h"
#include "channel_advisor.h"
#include "channel_names.h"
#include "race_monitor.h"
#include "wifi_labels.h"

inline const char kBands[] = "ABEFRL";

// el id de RotorHazard en el selector de mangas ("analyzer/heat"): no es el de ninguna guardada (son UUID)
inline const QString kRotorHazardHeat = QStringLiteral("rotorhazard");

// En el aire: un piloto visto en el ultimo minuto (lo que se lista, se recomienda y se marca como mio). Pasado esto,
// el backend aun lo recuerda pero ya no cuenta
inline constexpr int kOnAirS = 60;

// Seguimiento de carrera: un piloto visto hace menos de esto sigue en el aire. El barrido del espectro va cada ~3 s
// pero los pilotos solo se vuelven a medir cada ~14 s (medido): con "solo los de este barrido" su propia portadora
// contaba como interferencia de su canal (30-40 dB) y como corte en 3 de cada 4 barridos
inline constexpr int kRaceHoldS = 30;

// el panel de ajustes, a la izquierda, como poco (ChannelAnalyzer::fitSide; en un movil en vertical, a todo el ancho)
inline constexpr int kSideWidth = 220;

inline QString pilotMhz(const Pilot &p) { return QString::number(p.freqMHz, 'f', 0); }

// como se muestra: su canal ("R5/A4" mientras no se elija cual es) o, si no tiene, sus MHz
inline QString pilotShown(const Pilot &p) { return p.name.isEmpty() ? pilotMhz(p) : chnames::resolved(p).label(); }

inline bool onAir(const Pilot &p) { return p.ageS < kOnAirS; }

inline advisor::Signal toSignal(const Pilot &p) {
    return advisor::Signal{p.freqMHz, p.bwMHz, p.system(), p.name.toStdString(), float(p.snrDb), p.ageS == 0};
}

// el piloto esta en uno de estos canales fijados: es de los mios
inline bool onPinned(const std::vector<advisor::Candidate> &pins, const Pilot &p) {
    return race::present(pins, {toSignal(p)}) > 0;
}

// que senal digital es, para la grafica ("HDZ") y la lista ("HDZero"); vacio = analogica
inline QString digitalTag(const Pilot &p, bool shortTag) {
    if (!p.isDigital()) return QString();
    if (p.system() == VideoSystem::HDZero) return shortTag ? QStringLiteral("HDZ") : QStringLiteral("HDZero");
    if (p.system() == VideoSystem::Dji) return QStringLiteral("DJI");
    return shortTag ? QStringLiteral("DIG") : QStringLiteral("digital");
}

inline QString chName(const advisor::Candidate &c) {
    return QString::fromStdString(c.name) + (c.hdzero ? QStringLiteral(" HDZero") : QString());
}

// Numero de pilotos para el auto-inicio: el maximo (todos los fijados) se muestra con un texto ("todos")
class AllSpinBox : public QSpinBox {
public:
    QString allText;
    void setAllText(const QString &t) {  // y vuelve a escribir el valor mostrado (cambio de idioma)
        allText = t;
        lineEdit()->setText(textFromValue(value()));
        updateGeometry();  // el ancho depende del texto (idioma)
    }
    // QSpinBox calcula su ancho con los numeros: se le suma lo que "todos" sea mas ancho que el mas largo
    QSize sizeHint() const override { return widen(QSpinBox::sizeHint()); }
    QSize minimumSizeHint() const override { return widen(QSpinBox::minimumSizeHint()); }

protected:
    QString textFromValue(int v) const override {
        return v == maximum() && !allText.isEmpty() ? allText : QSpinBox::textFromValue(v);
    }
    int valueFromText(const QString &t) const override {
        return t.compare(allText, Qt::CaseInsensitive) == 0 ? maximum() : QSpinBox::valueFromText(t);
    }
    QSize widen(QSize s) const {
        const QFontMetrics fm(font());
        const int extra = fm.horizontalAdvance(allText + QLatin1Char(' ')) -
                          fm.horizontalAdvance(QString::number(std::max(std::abs(minimum()), std::abs(maximum()))));
        if (extra > 0) s.rwidth() += extra;
        return s;
    }
    QValidator::State validate(QString &t, int &pos) const override {
        if (!allText.isEmpty() && allText.startsWith(t, Qt::CaseInsensitive))
            return t.size() == allText.size() ? QValidator::Acceptable : QValidator::Intermediate;
        return QSpinBox::validate(t, pos);
    }
};

inline Mark ratingMark(const advisor::Rating &r) {
    if (r.busy >= 0 || r.cost >= 8) return Mark::Bad;
    if (r.cost >= 3) return Mark::Warn;
    return Mark::Good;
}

inline QColor ratingColour(const advisor::Rating &r) { return markColour(ratingMark(r)); }

// la zona de desvio de un VTX (drawAir y la leyenda): rayada en diagonal y con los bordes marcados. Lisa y
// translucida no se distinguia del fondo naranja de las rafagas (visto con el adaptador, 4 MHz = unos 20 px)
inline void drawDriftZone(QPainter &p, const QRectF &r) {
    const QColor warn = warnColour();
    QColor tint = warn;
    tint.setAlpha(60);
    p.fillRect(r, tint);
    p.fillRect(r, QBrush(warn, Qt::BDiagPattern));
    p.setPen(QPen(warn, 1.5));
    p.drawLine(r.topLeft(), r.bottomLeft());
    p.drawLine(r.topRight(), r.bottomRight());
}

// "149-153 (Casa_5G)": los canales de un grupo y los nombres de sus redes (s = nullptr: solo los canales)
inline QString wifiGroupText(const advisor::WifiGroup &g, const QString &dash, const WifiScanner *s) {
    const QString chs = g.first == g.last ? QString::number(g.first)
                                          : QString::number(g.first) + dash + QString::number(g.last);
    return withWifiNames(chs, s, g.lo + advisor::kWifiOccupied / 2, g.hi - advisor::kWifiOccupied / 2);
}

// un boton encendido, con el fondo de resalte (Max hold; en vivo o el historial)
inline QString checkedButtonStyle() {
    return QStringLiteral("QToolButton:checked { background: palette(highlight); "
                          "color: palette(highlighted-text); border: 1px solid palette(highlight); "
                          "border-radius: %1px; padding: 3px; }")
        .arg(kButtonRadius);
}
