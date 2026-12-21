#include "race_report.h"

#include "app_name.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QMap>

#include <algorithm>
#include <cmath>

namespace racereport {

namespace {
struct T {
    Q_DECLARE_TR_FUNCTIONS(RaceReport)
};
using racerec::Cat;
using racerec::Ev;
using racerec::Event;
using racerec::raceTime;

// lo que necesita cada bloque de una carrera
struct Ctx {
    const racerec::Race &race;
    const QVector<Event> &events;
    const QVector<racerec::Episode> &episodes;
    double spanS;  // lo que abarcan las graficas de SNR (s desde la salida): la misma para todos sus pilotos
    const ImageSrc &imageSrc;  // vacio: las imagenes, dentro
};

const char *kStyle = R"(
body{font:15px/1.5 "Segoe UI",system-ui,sans-serif;color:#1f2328;background:#f6f7f9;margin:0}
main{max-width:980px;margin:0 auto;padding:28px 32px 40px}
h1{font-size:24px;font-weight:600;margin:0}
section+section{margin-top:40px}
.sub{color:#636c76;margin:2px 0 20px}
.cards{display:grid;grid-template-columns:repeat(4,1fr);gap:12px;margin-bottom:22px}
.card{background:#fff;border:1px solid #e1e4e8;border-radius:10px;padding:12px 14px}
.card .l{font-size:12.5px;color:#636c76}.card .v{font-size:20px;font-weight:600}
details{background:#fff;border:1px solid #e1e4e8;border-radius:10px;margin:0 0 10px;padding:0 16px}
details>summary{cursor:pointer;list-style:none;padding:12px 0;font-weight:600;display:flex;gap:10px;align-items:center;
  flex-wrap:wrap}
summary::-webkit-details-marker{display:none}
summary::before{content:"\25B8";color:#8c959f;width:10px}
details[open]>summary::before{content:"\25BE"}
.tag{font-size:12px;font-weight:500;padding:2px 9px;border-radius:999px}
.bad{background:#fdecea;color:#b42318}.warn{background:#fff4dc;color:#8a5a00}
.chg{background:#e7f0fd;color:#1a5fb4}.ok{background:#e8f6ec;color:#1e7a3c}.none{background:#eef0f2;color:#636c76}
.stats{color:#636c76;font-size:13.5px;margin:-4px 0 12px}
.ep{display:grid;grid-template-columns:200px 1fr;gap:16px;margin:0 0 14px;align-items:start}
.ep img{width:200px;border-radius:8px;display:block;cursor:zoom-in}
#zoomed{position:fixed;inset:0;z-index:9;background:rgba(0,0,0,.88);display:flex;flex-direction:column;
  align-items:center;justify-content:center;gap:10px;cursor:zoom-out}
#zoomed[hidden]{display:none}#zoomed img{max-width:96vw;max-height:88vh;border-radius:6px}
#zoomed p{color:#e6e8eb;margin:0;font-size:14px}
.ep h3{margin:2px 0 4px;font-size:15px}.ep p{margin:2px 0;font-size:13.5px;color:#444c56}
.dur{font-weight:400;color:#636c76}.rel{color:#8c959f;font-size:12.5px}.note{font-size:12.5px;color:#8c959f}
table{border-collapse:collapse;width:100%;font-size:13.5px;margin:0 0 14px}
td{padding:5px 8px;border-top:1px solid #eef0f2;vertical-align:top}td:first-child{width:76px;white-space:nowrap}
.inner{background:#fafbfc}
h2{font-size:20px;font-weight:600;margin:0 0 12px}
table.day{background:#fff;border:1px solid #e1e4e8;border-radius:10px;border-collapse:separate;border-spacing:0;
  width:auto;margin-bottom:8px}
table.day th,table.day td{padding:6px 10px;text-align:center;white-space:nowrap;border-top:1px solid #eef0f2}
table.day tr:first-child th{border-top:0;font-weight:500;font-size:12.5px;color:#636c76}
table.day td:first-child,table.day th:first-child{text-align:left;width:auto}
.lost h3{margin:2px 0 6px;font-size:15px}.lost table{width:auto}.lost td{padding-right:28px}
.lost td:first-child{width:auto}
svg.snr{width:100%;height:auto;display:block;margin:0 0 12px;font:11px "Segoe UI",system-ui,sans-serif}
svg.snr .grid{stroke:#eef0f2}svg.snr .axis{fill:#8c959f}svg.snr .thr{stroke:#d1242f;stroke-dasharray:4 3}
svg.snr .weak{fill:#fdecea}svg.snr polyline{fill:none;stroke:#1a5fb4;stroke-width:1.6;stroke-linejoin:round}
svg.snr .gap{fill:#e6e8eb}svg.snr .intr{fill:#e8890c}

@media print{details{break-inside:avoid}#zoomed{display:none}}
)";

// una imagen (img.zoom), en grande al hacer clic: la misma de la pagina, sin repetirla (cada una son ~60 KB); con un
// clic o Esc se cierra
const char *kScript = R"(
const z=document.getElementById('zoomed'),zi=z.querySelector('img'),zp=z.querySelector('p');
document.addEventListener('click',e=>{const t=e.target;
  if(t.classList.contains('zoom')){zi.src=t.src;zp.textContent=t.alt;z.hidden=false;}
  else if(!z.hidden&&z.contains(t))z.hidden=true;});
document.addEventListener('keydown',e=>{if(e.key==='Escape')z.hidden=true;});
)";

QString esc(const QString &s) { return s.toHtmlEscaped(); }
QString clock(const QDateTime &t) { return t.toString(QStringLiteral("HH:mm:ss")); }

// "5 min 38 s", "35 s", "1 h 2 min"
QString duration(double s) {
    const int t = std::max(0, static_cast<int>(std::lround(s)));
    if (t >= 3600) return T::tr("%1 h %2 min").arg(t / 3600).arg(t / 60 % 60);
    if (t >= 60) return T::tr("%1 min %2 s").arg(t / 60).arg(t % 60);
    return T::tr("%1 s").arg(t);
}

// "Race 1 · 18:30": el numero solo no basta (medido: el 5-12 hubo dos carreras 1 a 7; vuelve a 1 con cada ventana
// o al abrir la app)
QString raceName(const racerec::Race &r) { return T::tr("Race %1 · %2").arg(r.no).arg(clock(r.start).left(5)); }

// "Pilot 2 · R3 → R2", "Bea · R3 → R2"
QString pilotName(const racerec::Race &r, int pilot) {
    const bool has = pilot >= 0 && pilot < r.pilots.size();
    const QStringList ch = has ? r.pilots[pilot].channels : QStringList();
    const QString via = ch.join(QStringLiteral(" → "));
    return (has ? racerec::pilotName(r.pilots[pilot], pilot) : T::tr("Pilot %1").arg(pilot + 1)) +
           (ch.isEmpty() ? QString() : QStringLiteral(" · ") + via);
}

// el empeoramiento de la imagen de un video flojo (Ev::Shot); nada si no es una o no se apunto
const racerec::Episode *episodeOf(const Ctx &c, const Event &shot) {
    if (shot.kind != Ev::Shot) return nullptr;
    for (const auto &x : c.episodes)
        if (x.race == shot.race && x.pilot == shot.pilot && x.episode == shot.episode) return &x;
    return nullptr;
}

// cuando empieza: un corte, cuando se le dejo de ver (Event::fromS); un video flojo, cuando empeoro (su
// empeoramiento; el evento es el de su peor momento); lo demas, cuando paso
double startS(const Ctx &c, const Event &e) {
    if (e.kind == Ev::Lost && e.fromS >= 0) return e.fromS;
    if (const racerec::Episode *ep = episodeOf(c, e)) return ep->startS;
    return e.raceS;
}

// un "OK" sin ningun problema antes de su piloto en esa carrera: no dice nada (medido: el 5-12, uno por piloto a los
// +0:38, en cuanto lleva race::kMinSweeps barridos); el que llega tras un problema si, se ha recuperado
bool saysNothing(const Ctx &c, const Event &ok) {
    if (ok.kind != Ev::Ok) return false;
    return std::none_of(c.events.begin(), c.events.end(), [&](const Event &e) {
        const Cat cat = racerec::category(e.kind);
        return e.race == ok.race && e.pilot == ok.pilot && e.raceS < ok.raceS &&
               (cat == Cat::Serious || cat == Cat::Warning);
    });
}

// por orden de cuando empieza cada uno; sin los que no dicen nada (saysNothing)
QVector<const Event *> raceEvents(const Ctx &c, int pilot, bool allPilots) {
    QVector<const Event *> out;
    for (const Event &e : c.events)
        if (e.race == c.race.no && (allPilots || e.pilot == pilot) && !saysNothing(c, e)) out << &e;
    std::stable_sort(out.begin(), out.end(),
                     [&](const Event *a, const Event *b) { return startS(c, *a) < startS(c, *b); });
    return out;
}

// sus cortes (racerec::dropouts), con los cambios de canal que se le han aplicado
QVector<racerec::Gap> gapsOf(const Ctx &c, int pilot) {
    QVector<double> moves;
    for (const Event *e : raceEvents(c, pilot, false))
        if (e->kind == Ev::Applied) moves << e->raceS;
    return racerec::dropouts(c.race.pilots[pilot], moves);
}

QDateTime at(const Ctx &c, double s) { return c.race.start.addMSecs(qint64(s * 1000)); }

QString tag(const char *cls, const QString &text) {
    return QStringLiteral("<span class=\"tag %1\">%2</span>").arg(QLatin1String(cls), esc(text));
}

// lo que dice un evento en una lista: un corte o un video flojo van a la hora en que empezaron (startS), asi que
// dicen hasta cuando (y el video flojo, su peor momento, que es cuando se apunto); lo demas, su detalle
QString spanDetail(const Ctx &c, const Event &e) {
    if (e.kind == Ev::Lost && e.fromS >= 0) return T::tr("until %1, when it was seen again").arg(clock(e.when));
    const racerec::Episode *ep = episodeOf(c, e);
    if (!ep) return e.detail;
    if (!ep->end.isValid()) return T::tr("until the end · worst moment %1: %2").arg(clock(e.when), e.detail);
    return T::tr("until %1 (%2) · worst moment %3: %4")
        .arg(clock(ep->end), duration(ep->endS - ep->startS), clock(e.when), e.detail);
}

// hora (y debajo, desde la salida) y que paso, por filas
QString eventTable(const Ctx &c, const QVector<const Event *> &es, bool withPilot) {
    QString h = QStringLiteral("<table>");
    for (const Event *e : es) {
        QString what = esc(e->what);
        const QString detail = spanDetail(c, *e);
        if (!detail.isEmpty()) what += QStringLiteral(" · ") + esc(detail);
        if (withPilot && e->pilot >= 0)
            what = QStringLiteral("<b>%1</b> · ").arg(esc(pilotName(c.race, e->pilot))) + what;
        // los que empiezan antes de apuntarse (corte, video flojo), a esa hora; los demas, a la suya tal cual
        const double from = startS(c, *e);
        // las estadisticas del momento, en su ayuda: las de su piloto ya van arriba
        const QString title = e->stats.isEmpty() ? QString() : QStringLiteral(" title=\"%1\"").arg(esc(e->stats));
        h += QStringLiteral("<tr%4><td>%1<br><span class=\"rel\">+%2</span></td><td>%3</td></tr>")
                 .arg(clock(from != e->raceS ? at(c, from) : e->when), raceTime(from), what, title);
    }
    return h + QStringLiteral("</table>");
}

// un empeoramiento: su imagen, de que hora a que hora y su peor momento
QString episodeBlock(const Ctx &c, const Event &shot) {
    const racerec::Episode *ep = episodeOf(c, shot);
    QString span, rel;
    if (ep && ep->end.isValid()) {
        span = QStringLiteral("%1 – %2 <span class=\"dur\">(%3)</span>")
                   .arg(clock(ep->start), clock(ep->end), duration(ep->endS - ep->startS));
        rel = T::tr("+%1 to +%2 from the start").arg(raceTime(ep->startS), raceTime(ep->endS));
    } else if (ep) {
        span = T::tr("%1 – until the end").arg(clock(ep->start));
        rel = T::tr("from +%1").arg(raceTime(ep->startS));
    }
    const QString worst = T::tr("Worst moment: %1 (+%2, sweep %3), on %4: %5.")
                              .arg(clock(shot.when), raceTime(shot.raceS)).arg(shot.sweep)
                              .arg(esc(shot.channel), esc(shot.detail));
    // su pie al verla en grande: de quien y de cuando
    const QString caption = pilotName(c.race, shot.pilot) + QStringLiteral(" · ") + clock(shot.when) +
                            QStringLiteral(" (+") + raceTime(shot.raceS) + QStringLiteral(") · ") + shot.detail;
    // ya guardada al lado (los datos exportados): enlazada; si no, dentro
    const QString src = c.imageSrc
                            ? esc(c.imageSrc(shot))
                            : QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(shot.jpeg.toBase64());
    return QStringLiteral("<div class=\"ep\"><img class=\"zoom\" src=\"%1\" alt=\"%7\" "
                          "title=\"%8\"><div><h3>%2%3</h3><p class=\"rel\">%4</p><p>%5</p>"
                          "<p class=\"note\">%6</p></div></div>")
        .arg(src, esc(T::tr("Weak video")), span.isEmpty() ? QString()
             : QStringLiteral(" · ") + span, esc(rel), worst,
             esc(T::tr("What the adapter received in the pits, not what the pilot saw in the goggles.")),
             esc(caption), esc(T::tr("Click to enlarge")));
}

// ---- grafica de SNR de un piloto (SVG dentro de la pagina), por capas ----
struct Geometry {
    static constexpr double kW = 900, kH = 150, kLeft = 30, kRight = 10, kTop = 14, kBottom = 20;
    double spanS = 1, maxDb = 50;
    double x(double s) const { return kLeft + (kW - kLeft - kRight) * std::clamp(s / spanS, 0.0, 1.0); }
    double y(double db) const { return kTop + (kH - kTop - kBottom) * (1 - std::clamp(db / maxDb, 0.0, 1.0)); }
    double bottom() const { return kH - kBottom; }
};

QString num(double v) { return QString::number(v, 'f', 1); }  // con punto: es SVG, no texto para leer

// las rayas cada 10 dB, el tiempo desde la salida (unas 8 marcas) y el umbral de video flojo
QString drawAxes(const Geometry &g) {
    QString h;
    for (int db = 0; db <= g.maxDb; db += 10)
        h += QStringLiteral("<line class=\"grid\" x1=\"%1\" x2=\"%2\" y1=\"%3\" y2=\"%3\"/>"
                            "<text class=\"axis\" x=\"%4\" y=\"%5\" text-anchor=\"end\">%6</text>")
                 .arg(num(g.x(0)), num(g.x(g.spanS)), num(g.y(db)), num(g.x(0) - 4), num(g.y(db) + 4))
                 .arg(db);
    double step = 15;
    for (double st : {15, 30, 60, 120, 300, 600, 900, 1800, 3600})
        if (g.spanS / st <= 8) {
            step = st;
            break;
        }
    for (double t = 0; t <= g.spanS + 0.5; t += step)
        h += QStringLiteral("<text class=\"axis\" x=\"%1\" y=\"%2\" text-anchor=\"middle\">%3</text>")
                 .arg(num(g.x(t)), num(Geometry::kH - 5), racerec::raceTime(t));
    return h + QStringLiteral("<line class=\"thr\" x1=\"%1\" x2=\"%2\" y1=\"%3\" y2=\"%3\"/>")
                   .arg(num(g.x(0)), num(g.x(g.spanS)), num(g.y(race::kLowSnrDb)));
}

// sus empeoramientos (race::Evidence), sombreados de principio a fin
QString drawEpisodes(const Ctx &c, int pilot, const Geometry &g) {
    QString h;
    for (const auto &e : c.episodes)
        if (e.race == c.race.no && e.pilot == pilot) {
            const double to = e.end.isValid() ? e.endS : g.spanS;
            h += QStringLiteral("<rect class=\"weak\" x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\"/>")
                     .arg(num(g.x(e.startS)), num(Geometry::kTop), num(std::max(1.0, g.x(to) - g.x(e.startS))),
                          num(g.bottom() - Geometry::kTop));
        }
    return h;
}

// sus cortes (racerec::dropouts), sombreados en gris de principio a fin
QString drawGaps(const QVector<racerec::Gap> &gaps, const Geometry &g) {
    QString h;
    for (const racerec::Gap &x : gaps)
        h += QStringLiteral("<rect class=\"gap\" x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\"/>")
                 .arg(num(g.x(x.fromS)), num(Geometry::kTop), num(std::max(1.0, g.x(x.toS) - g.x(x.fromS))),
                      num(g.bottom() - Geometry::kTop));
    return h;
}

// la SNR de cada barrido en que se midio, partida donde no se le ve; los barridos con un intruso encima, puntos
QString drawSamples(const QVector<racerec::Sample> &ss, const Geometry &g) {
    QString h, line;
    const auto flush = [&] {
        if (!line.isEmpty()) h += QStringLiteral("<polyline points=\"%1\"/>").arg(line.trimmed());
        line.clear();
    };
    for (const racerec::Sample &x : ss) {
        if (!x.seen) {
            flush();
            continue;
        }
        if (!x.measured) continue;
        line += num(g.x(x.raceS)) + QLatin1Char(',') + num(g.y(x.snr)) + QLatin1Char(' ');
        if (x.intruder)
            h += QStringLiteral("<circle class=\"intr\" cx=\"%1\" cy=\"%2\" r=\"3\"/>")
                     .arg(num(g.x(x.raceS)), num(g.y(x.snr)));
    }
    flush();
    return h;
}

// nada si no se le ha medido la SNR nunca
QString snrChart(const Ctx &c, int pilot, const QVector<racerec::Gap> &gaps) {
    const QVector<racerec::Sample> &ss = c.race.pilots[pilot].samples;
    Geometry g;
    g.spanS = c.spanS;
    bool any = false;
    for (const auto &x : ss)
        if (x.measured) {
            any = true;
            g.maxDb = std::max(g.maxDb, std::ceil(double(x.snr) / 10) * 10);
        }
    if (!any) return QString();
    return QStringLiteral("<svg class=\"snr\" viewBox=\"0 0 %1 %2\" role=\"img\" aria-label=\"%3\">")
               .arg(Geometry::kW)
               .arg(Geometry::kH)
               .arg(esc(T::tr("SNR at each sweep"))) +
           drawEpisodes(c, pilot, g) + drawGaps(gaps, g) + drawAxes(g) + drawSamples(ss, g) +
           QStringLiteral("</svg>");
}

// lo que abarcan las graficas: hasta el ultimo barrido o evento
double chartSpan(const racerec::Race &r, const QVector<const Event *> &all) {
    // acabada, hasta su final: lo que se apunta despues (Aplicar, para la siguiente) no la alarga
    if (r.end.isValid()) return std::max(1.0, r.start.msecsTo(r.end) / 1000.0);
    double s = 0;
    for (const Event *e : all) s = std::max(s, e->raceS);
    for (const auto &p : r.pilots)
        if (!p.samples.isEmpty()) s = std::max(s, p.samples.back().raceS);
    return std::max(1.0, s);
}

// sus cortes, como los empeoramientos pero sin imagen (no la hay: no se le ve): de que hora a que hora y en que canal
QString dropoutBlock(const Ctx &c, int pilot, const QVector<racerec::Gap> &gaps) {
    if (gaps.isEmpty()) return QString();
    double total = 0;
    QString rows;
    for (const racerec::Gap &x : gaps) {
        total += x.toS - x.fromS;
        rows += QStringLiteral("<tr><td><b>%1 – %2</b> <span class=\"dur\">(%3)</span></td>"
                               "<td class=\"rel\">%4</td><td>%5</td></tr>")
                    .arg(clock(at(c, x.fromS)), clock(at(c, x.toS)), duration(x.toS - x.fromS),
                         esc(T::tr("+%1 to +%2 from the start").arg(raceTime(x.fromS), raceTime(x.toS))),
                         esc(c.race.pilots[pilot].channels.value(x.channel)));
    }
    const int n = int(gaps.size());
    return QStringLiteral("<div class=\"lost\"><h3>%1</h3><table>%2</table><p class=\"note\">%3</p></div>")
        .arg(esc(T::tr("Pilot not seen: %n time(s), %1 in total", nullptr, n).arg(duration(total))), rows,
             esc(T::tr("From its last SNR measured before (pilots are measured every ~14 s) to the sweep that sees "
                       "it again. Under 30 s without it is not counted.")));
}

// el cambio de canal para la carrera siguiente (Ev::Move, al parar) y si se aplico (Ev::Applied, al mismo canal):
// "For the next race: move to R5. Applied."; nada si no hay ninguno
QString movesLine(const Ctx &c, int pilot) {
    QString to;
    bool applied = false;
    for (const Event *e : raceEvents(c, pilot, false)) {
        if (e->kind == Ev::Move && !e->to.isEmpty()) {
            to = e->to;
            applied = false;
        }
        if (e->kind == Ev::Applied && !to.isEmpty() && e->to == to) applied = true;
    }
    if (to.isEmpty()) return QString();
    return T::tr("For the next race: move to %1.").arg(to) +
           (applied ? QLatin1Char(' ') + T::tr("Applied.") : QString());
}

// la ultima vez que se vio a su piloto (s desde el seguimiento, de sus muestras); -1 si nunca
double lastSeenS(const racerec::Pilot &p) {
    for (auto it = p.samples.rbegin(); it != p.samples.rend(); ++it)
        if (it->seen) return it->raceS;
    return -1;
}

// Una carrera que sigue sin nadie mas de esto (s) no ha acabado sola: la parada automatica salta a ~1,5 min sin
// pilotos (kRaceHoldS + kLandedS, src/channel_analyzer.cpp). Medido (5-12, carrera 7): de 13:55 a 15:17, sin nada
// despues de las 14:10
constexpr double kIdleS = 120;

QString statsLine(const race::ChannelHealth &h) {
    const int intr = h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0;
    const QLocale l;
    // barridos, no cortes (un corte, racerec::dropouts, dura varios y su etiqueta los cuenta aparte), y de cuantos
    // (medido: el 5-12, "185 corte(s)" sin saber de cuantos)
    return T::tr("SNR %1 / %2 dB · quality %3 dB · %4 of %5 sweeps without it (%6 %) · intruders %7 % · "
                 "interference %8 dB")
        .arg(h.snr_med, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0).arg(h.quality, 0, 'f', 0).arg(h.lost)
        .arg(racerec::lostOf(h)).arg(racerec::lostPercent(h)).arg(intr).arg(l.toString(h.channel_cost, 'f', 1));
}

const QString kThermometer = QStringLiteral("\U0001F321");

// desviado de su canal (race::maybeHot): cuanto, en cuantos barridos y por que; vacio si no
QString driftLine(const race::ChannelHealth &h) {
    if (!race::maybeHot(h)) return {};
    const QString mhz = (h.drift_mhz > 0 ? QStringLiteral("+") : QString()) + QLocale().toString(h.drift_mhz, 'f', 1);
    return kThermometer + QLatin1Char(' ') +
           T::tr("%1 MHz off its channel in %2 of %3 sweeps: the VTX may be drifting because it is overheating, or be "
                 "on a nearby channel.")
               .arg(mhz)
               .arg(h.drifted)
               .arg(h.seen);
}

// shots, lost: sus eventos Shot y Lost (avisos con su propia etiqueta); gaps: sus cortes
QString pilotTags(const racerec::Row &r, int shots, int gaps, int lost) {
    if (r.noData()) return tag("none", T::tr("no data"));
    QString t;
    if (r.neverSeen()) t += tag("bad", T::tr("never seen"));
    if (r.rec && race::maybeHot(r.rec->health))
        t += tag("warn", kThermometer + QLatin1Char(' ') + T::tr("off channel"));
    if (r.n[0]) t += tag("bad", T::tr("%n serious", nullptr, r.n[0]));
    if (shots) t += tag("warn", T::tr("%n weak video(s)", nullptr, shots));
    if (gaps) t += tag("warn", T::tr("%n dropout(s)", nullptr, gaps));
    if (r.n[1] > shots + lost) t += tag("warn", T::tr("%n warning(s)", nullptr, r.n[1] - shots - lost));
    if (r.n[2]) t += tag("chg", T::tr("%n change(s)", nullptr, r.n[2]));
    return t.isEmpty() ? tag("ok", T::tr("no trouble")) : t;
}

QString pilotSection(const Ctx &c, const racerec::Row &r) {
    const QVector<const Event *> es = raceEvents(c, r.pilot, false);
    QVector<const Event *> shots, others;
    // sus cortes (Ev::Lost) ya van en su lista (dropoutBlock) y su resumen final es la linea de arriba (statsLine):
    // no otra vez en sus eventos (en la cronologia, si)
    int lost = 0;
    for (const Event *e : es) {
        if (e->kind == Ev::Lost) lost++;
        else if (e->kind != Ev::Summary) (e->kind == Ev::Shot ? shots : others) << e;
    }
    std::sort(shots.begin(), shots.end(), [](const Event *a, const Event *b) { return a->episode < b->episode; });
    const QVector<racerec::Gap> gaps = gapsOf(c, r.pilot);
    const bool hot = r.rec && race::maybeHot(r.rec->health);
    QString h = QStringLiteral("<details%1><summary>%2 %3</summary>")
                    .arg(r.score() > 0 || !gaps.isEmpty() || hot ? QStringLiteral(" open") : QString(),
                         esc(pilotName(c.race, r.pilot)), pilotTags(r, int(shots.size()), int(gaps.size()), lost));
    if (r.rec && r.rec->health.seen > 0)
        h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(statsLine(r.rec->health)));
    if (hot) h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(driftLine(r.rec->health)));
    if (const double last = lastSeenS(c.race.pilots[r.pilot]); last >= 0)
        h += QStringLiteral("<p class=\"stats\">%1</p>")
                 .arg(esc(T::tr("Last seen %1 (+%2).").arg(clock(at(c, last)), raceTime(last))));
    if (const QString m = movesLine(c, r.pilot); !m.isEmpty())
        h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(m));
    h += snrChart(c, r.pilot, gaps);
    for (const Event *s : shots) h += episodeBlock(c, *s);
    h += dropoutBlock(c, r.pilot, gaps);
    if (!others.isEmpty())
        h += QStringLiteral("<details class=\"inner\"><summary>%1</summary>%2</details>")
                 .arg(esc(T::tr("Events (%1)").arg(others.size())), eventTable(c, others, false));
    return h + QStringLiteral("</details>");
}

QString card(const QString &label, const QString &value) {
    return QStringLiteral("<div class=\"card\"><div class=\"l\">%1</div><div class=\"v\">%2</div></div>")
        .arg(esc(label), esc(value));
}

// de un vistazo: peor video, empeoramientos, cambios y los que no han tenido problemas
QString cards(const Ctx &c, const QVector<racerec::Row> &rows) {
    // el peor video: el primero de los que han tenido problemas y se han visto (rows: del peor al mejor). Si nadie
    // los ha tenido, nadie (medido: el de menos calidad salia a la vez de peor y entre los sin problemas)
    const racerec::Row *worst = nullptr;
    for (const auto &r : rows)
        if (!worst && r.pilot >= 0 && r.score() > 0 && r.rec && r.rec->health.seen > 0) worst = &r;
    int shots = 0;
    QMap<int, QString> moves;  // los cambios de canal para la carrera siguiente, por piloto: "R2 → R5"
    for (const Event *e : raceEvents(c, -1, true)) {
        shots += e->kind == Ev::Shot;
        if (e->kind == Ev::Move && !e->to.isEmpty()) moves[e->pilot] = e->channel + QStringLiteral(" → ") + e->to;
    }
    const QStringList next = moves.values();
    QStringList fine;
    for (const auto &r : rows)
        if (r.pilot >= 0 && r.score() == 0 && r.rec && !r.neverSeen() && !r.noData() && gapsOf(c, r.pilot).isEmpty())
            fine << r.rec->channels.join(QStringLiteral(" → "));
    const QString worstTxt = !worst ? QStringLiteral("–")
                                    : T::tr("%1 (%2) · %3 dB")
                                          .arg(racerec::pilotName(*worst->rec, worst->pilot))
                                          .arg(worst->rec->channels.join(QStringLiteral(" → ")))
                                          .arg(worst->rec->health.quality, 0, 'f', 0);
    return QStringLiteral("<div class=\"cards\">") + card(T::tr("Worst video"), worstTxt) +
           card(T::tr("Weak video episodes"), QString::number(shots)) +
           card(T::tr("For the next race"), next.isEmpty() ? QStringLiteral("–") : next.join(QStringLiteral(", "))) +
           card(T::tr("No trouble"), fine.isEmpty() ? QStringLiteral("–") : fine.join(QStringLiteral(", "))) +
           QStringLiteral("</div>");
}

// ---- resumen del dia por canal (informe de todas las carreras) ----
// una celda: como le fue a un canal en una carrera
struct DayCell {
    enum Kind { None, Seen, NeverSeen, MovedAway } kind = None;
    float quality = 0;
    QString to;            // MovedAway: a donde
    bool trouble = false;  // algun grave o aviso en este canal (Event::channel), o su piloto no se vio
};
struct DayRow {
    QString channel;
    double mhz = 1e9;  // para ordenar; sin saberlo, al final
    QVector<DayCell> cells;  // una por carrera de la tabla
};

// la salud de cada piloto es de su ultimo canal (tras moverlo vuelve a empezar): ese lleva la calidad y los
// anteriores dicen a donde se movio
QVector<DayRow> dayRows(const QVector<const racerec::Race *> &races, const QVector<Event> &events) {
    QVector<DayRow> rows;
    const auto rowOf = [&](const QString &name) -> DayRow & {
        for (DayRow &r : rows)
            if (r.channel == name) return r;
        rows.push_back(DayRow{name, 1e9, QVector<DayCell>(races.size())});
        return rows.back();
    };
    for (int k = 0; k < races.size(); k++)
        for (const racerec::Pilot &p : races[k]->pilots)
            for (int j = 0; j < p.channels.size(); j++) {
                DayRow &row = rowOf(p.channels[j]);
                DayCell &cell = row.cells[k];
                const bool last = j == p.channels.size() - 1;
                if (!last) cell = DayCell{DayCell::MovedAway, 0, p.channels[j + 1], false};
                else if (p.health.seen > 0) cell = DayCell{DayCell::Seen, p.health.quality, {}, false};
                else cell = DayCell{DayCell::NeverSeen, 0, {}, true};
                if (last && p.health.ch.mhz > 0) row.mhz = p.health.ch.mhz;
                for (const Event &e : events)
                    if (e.race == races[k]->no && e.channel == row.channel &&
                        (racerec::category(e.kind) == Cat::Serious || racerec::category(e.kind) == Cat::Warning))
                        cell.trouble = true;
            }
    std::stable_sort(rows.begin(), rows.end(), [](const DayRow &a, const DayRow &b) { return a.mhz < b.mhz; });
    return rows;
}

QString dayCell(const DayCell &c) {
    switch (c.kind) {
    case DayCell::Seen:
        return QStringLiteral("<td class=\"%1\">%2 dB</td>")
            .arg(QLatin1String(c.trouble ? "warn" : "ok"))
            .arg(c.quality, 0, 'f', 0);
    case DayCell::NeverSeen: return QStringLiteral("<td class=\"bad\">%1</td>").arg(esc(T::tr("never seen")));
    case DayCell::MovedAway:
        return QStringLiteral("<td class=\"%1\">%2</td>")
            .arg(QLatin1String(c.trouble ? "warn" : "chg"), esc(QStringLiteral("→ ") + c.to));
    case DayCell::None: break;
    }
    return QStringLiteral("<td></td>");
}

// por canal, como le fue en cada carrera (las que tienen a alguien visto, de la primera a la ultima), en cuantas
// tuvo problemas y su calidad mediana. Vacio con menos de dos carreras
QString daySummary(const QVector<racerec::Race> &all, const QVector<Event> &events) {
    QVector<const racerec::Race *> races;
    for (const racerec::Race &r : all)
        if (r.anySeen()) races << &r;
    if (races.size() < 2) return QString();
    QString h = QStringLiteral("<section><h2>%1</h2><table class=\"day\"><tr><th></th>")
                    .arg(esc(T::tr("Summary by channel")));
    for (const racerec::Race *r : races)
        h += QStringLiteral("<th class=\"race\">%1<br><span class=\"rel\">%2</span></th>")
                 .arg(esc(T::tr("Race %1").arg(r->no)), clock(r->start).left(5));
    h += QStringLiteral("<th>%1</th><th>%2</th></tr>").arg(esc(T::tr("Trouble")), esc(T::tr("Median quality")));
    for (const DayRow &row : dayRows(races, events)) {
        int used = 0, trouble = 0;
        QVector<float> q;
        h += QStringLiteral("<tr><th>%1</th>").arg(esc(row.channel));
        for (const DayCell &c : row.cells) {
            h += dayCell(c);
            used += c.kind != DayCell::None;
            trouble += c.trouble;
            if (c.kind == DayCell::Seen) q << c.quality;
        }
        std::sort(q.begin(), q.end());
        const QString med = q.isEmpty() ? QStringLiteral("–") : QStringLiteral("%1 dB").arg(q[q.size() / 2], 0, 'f', 0);
        h += QStringLiteral("<td>%1</td><td>%2</td></tr>")
                 .arg(esc(T::tr("%1 of %2").arg(trouble).arg(used)), med);
    }
    return h + QStringLiteral("</table></section>");
}

QString raceSection(const Ctx &c, const QVector<racerec::Row> &rows) {
    const QVector<const Event *> all = raceEvents(c, -1, true);
    // acabada, su final (Aplicar, despues de parar, no la alarga); si no, el ultimo evento (van por cuando
    // empiezan: un corte, antes)
    QDateTime end = c.race.end;
    if (!end.isValid()) {
        end = c.race.start;
        for (const Event *e : all) end = std::max(end, e->when);
    }
    int sweeps = 0;
    for (const Event *e : all) sweeps = std::max(sweeps, e->sweep);
    QStringList first;
    for (const auto &p : c.race.pilots) first << p.channels.value(0);
    const QString date = QLocale().toString(c.race.start.date(), QLocale::LongFormat);
    const int n = int(c.race.pilots.size());
    QString sub = T::tr("%1 – %2 (%3) · %n pilot(s) on %4 · %5 sweeps", nullptr, n)
                      .arg(clock(c.race.start), clock(end), duration(c.race.start.secsTo(end)),
                           first.join(QStringLiteral(", ")))
                      .arg(sweeps);
    // siguio mucho sin nadie (kIdleS): desde cuando, para saber cuando acabo de verdad
    double last = -1;
    for (const auto &p : c.race.pilots) last = std::max(last, lastSeenS(p));
    if (last >= 0 && c.race.start.msecsTo(end) / 1000.0 - last > kIdleS)
        sub += T::tr(" · no pilot seen after %1 (+%2)").arg(clock(at(c, last)), raceTime(last));
    QString h = QStringLiteral("<section><h1>%1</h1><p class=\"sub\">%2</p>")
                    .arg(esc(raceName(c.race) + QStringLiteral(" · ") + date), esc(sub));
    h += cards(c, rows);
    if (std::any_of(c.race.pilots.begin(), c.race.pilots.end(), [](const racerec::Pilot &p) {
            return std::any_of(p.samples.begin(), p.samples.end(), [](const auto &x) { return x.measured; });
        }))
        h += QStringLiteral("<p class=\"note\">%1</p>")
                 .arg(esc(T::tr("Charts: SNR at each sweep (dB) against the time from the start. The video is weak "
                                "below the dashed line (%1 dB); red band: weak video; grey band: its pilot not "
                                "seen; orange dots: someone else on its channel.")
                              .arg(race::kLowSnrDb, 0, 'f', 0)));
    for (const auto &r : rows)
        if (r.pilot >= 0) h += pilotSection(c, r);
    h += QStringLiteral("<details><summary>%1</summary>%2</details>")
             .arg(esc(T::tr("Timeline (%n event(s))", nullptr, int(all.size()))), eventTable(c, all, true));
    return h + QStringLiteral("</section>");
}
}  // namespace

QString html(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
             const QVector<racerec::Episode> &episodes, int race, const ImageSrc &imageSrc) {
    QString body = race == 0 ? daySummary(races, events) : QString();
    QString title = T::tr("Race report") + QStringLiteral(" · ") + QLatin1String(kAppName);
    for (int i = races.size() - 1; i >= 0; i--) {  // la ultima primero
        const racerec::Race &r = races[i];
        if (race != 0 && r.no != race) continue;
        if (race != 0) title = raceName(r) + QStringLiteral(" · ") + title;  // varias abiertas en el navegador
        Ctx c{r, events, episodes, 1, imageSrc};
        c.spanS = chartSpan(r, raceEvents(c, -1, true));
        body += raceSection(c, racerec::rows(races, events, r.no));
    }
    return QStringLiteral("<!DOCTYPE html>\n<html lang=\"%1\"><head><meta charset=\"utf-8\">"
                          "<meta name=\"viewport\" content=\"width=device-width\"><title>%2</title><style>%3</style>"
                          "</head><body><main>%4</main><div id=\"zoomed\" hidden><img alt=\"\"><p></p></div>"
                          "<script>%5</script></body></html>\n")
        .arg(QLocale().bcp47Name(), esc(title), QLatin1String(kStyle), body, QLatin1String(kScript));
}

QString autosaveName(const racerec::Race &race) {
    return QStringLiteral("carrera-%1-%2").arg(race.start.toString(QStringLiteral("yyyyMMdd-HHmmss"))).arg(race.no);
}

QStringList savedReports(const QString &dir, const QStringList &others, int max) {
    QFileInfoList all = QDir(dir).entryInfoList({QStringLiteral("*.html")}, QDir::Files);
    for (const QString &fn : others) all << QFileInfo(fn);
    std::stable_sort(all.begin(), all.end(),
                     [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    QStringList out;
    for (const QFileInfo &f : all) {
        const QString path = f.absoluteFilePath();
        if (out.size() >= max) break;
        if (f.isFile() && !out.contains(path)) out << path;
    }
    return out;
}

}  // namespace racereport
