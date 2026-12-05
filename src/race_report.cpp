#include "race_report.h"

#include "app_name.h"

#include <QCoreApplication>
#include <QLocale>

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
.ep{display:grid;grid-template-columns:288px 1fr;gap:16px;margin:0 0 14px;align-items:start}
.ep img{width:288px;border-radius:8px;display:block}
.ep h3{margin:2px 0 4px;font-size:15px}.ep p{margin:2px 0;font-size:13.5px;color:#444c56}
.dur{font-weight:400;color:#636c76}.rel{color:#8c959f;font-size:12.5px}.note{font-size:12.5px;color:#8c959f}
table{border-collapse:collapse;width:100%;font-size:13.5px;margin:0 0 14px}
td{padding:5px 8px;border-top:1px solid #eef0f2;vertical-align:top}td:first-child{width:76px;white-space:nowrap}
.inner{background:#fafbfc}
@media print{details{break-inside:avoid}}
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

// "Pilot 2 · R3 → R2"
QString pilotName(const racerec::Race &r, int pilot) {
    const QStringList ch = pilot >= 0 && pilot < r.pilots.size() ? r.pilots[pilot].channels : QStringList();
    const QString via = ch.join(QStringLiteral(" → "));
    return T::tr("Pilot %1").arg(pilot + 1) + (ch.isEmpty() ? QString() : QStringLiteral(" · ") + via);
}

QVector<const Event *> raceEvents(const Ctx &c, int pilot, bool allPilots) {
    QVector<const Event *> out;
    for (const Event &e : c.events)
        if (e.race == c.race.no && (allPilots || e.pilot == pilot)) out << &e;
    std::stable_sort(out.begin(), out.end(), [](const Event *a, const Event *b) { return a->when < b->when; });
    return out;
}

QString tag(const char *cls, const QString &text) {
    return QStringLiteral("<span class=\"tag %1\">%2</span>").arg(QLatin1String(cls), esc(text));
}

// hora (y debajo, desde la salida) y que paso, por filas
QString eventTable(const Ctx &c, const QVector<const Event *> &es, bool withPilot) {
    QString h = QStringLiteral("<table>");
    for (const Event *e : es) {
        QString what = esc(e->what);
        if (!e->detail.isEmpty()) what += QStringLiteral(" · ") + esc(e->detail);
        if (withPilot && e->pilot >= 0)
            what = QStringLiteral("<b>%1</b> · ").arg(esc(pilotName(c.race, e->pilot))) + what;
        h += QStringLiteral("<tr><td>%1<br><span class=\"rel\">+%2</span></td><td>%3</td></tr>")
                 .arg(clock(e->when), raceTime(e->raceS), what);
    }
    return h + QStringLiteral("</table>");
}

// un empeoramiento: su imagen, de que hora a que hora y su peor momento
QString episodeBlock(const Ctx &c, const Event &shot) {
    const racerec::Episode *ep = nullptr;
    for (const auto &x : c.episodes)
        if (x.race == shot.race && x.pilot == shot.pilot && x.episode == shot.episode) ep = &x;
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
    return QStringLiteral("<div class=\"ep\"><img src=\"data:image/jpeg;base64,%1\" alt=\"\"><div>"
                          "<h3>%2%3</h3><p class=\"rel\">%4</p><p>%5</p><p class=\"note\">%6</p></div></div>")
        .arg(QString::fromLatin1(shot.jpeg.toBase64()), esc(T::tr("Weak video")), span.isEmpty() ? QString()
             : QStringLiteral(" · ") + span, esc(rel), worst,
             esc(T::tr("What the adapter received in the pits, not what the pilot saw in the goggles.")));
}

QString statsLine(const race::ChannelHealth &h) {
    const int intr = h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0;
    const QLocale l;
    return T::tr("SNR %1 / %2 dB · quality %3 dB · %4 dropout(s) · intruders %5 % · interference %6 dB")
        .arg(h.snr_med, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0).arg(h.quality, 0, 'f', 0).arg(h.lost).arg(intr)
        .arg(l.toString(h.channel_cost, 'f', 1));
}

QString pilotTags(const racerec::Row &r, int shots) {
    if (r.noData()) return tag("none", T::tr("no data"));
    QString t;
    if (r.neverSeen()) t += tag("bad", T::tr("never seen"));
    if (r.n[0]) t += tag("bad", T::tr("%n serious", nullptr, r.n[0]));
    if (shots) t += tag("warn", T::tr("%n weak video(s)", nullptr, shots));
    if (r.n[1] > shots) t += tag("warn", T::tr("%n warning(s)", nullptr, r.n[1] - shots));
    if (r.n[2]) t += tag("chg", T::tr("%n change(s)", nullptr, r.n[2]));
    return t.isEmpty() ? tag("ok", T::tr("no trouble")) : t;
}

QString pilotSection(const Ctx &c, const racerec::Row &r) {
    const QVector<const Event *> es = raceEvents(c, r.pilot, false);
    QVector<const Event *> shots, others;
    for (const Event *e : es) (e->kind == Ev::Shot ? shots : others) << e;
    std::sort(shots.begin(), shots.end(), [](const Event *a, const Event *b) { return a->episode < b->episode; });
    QString h = QStringLiteral("<details%1><summary>%2 %3</summary>")
                    .arg(r.score() > 0 ? QStringLiteral(" open") : QString(), esc(pilotName(c.race, r.pilot)),
                         pilotTags(r, int(shots.size())));
    if (r.rec && r.rec->health.seen > 0)
        h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(statsLine(r.rec->health)));
    for (const Event *s : shots) h += episodeBlock(c, *s);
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
    int shots = 0, changes = 0;
    for (const Event *e : raceEvents(c, -1, true)) {
        shots += e->kind == Ev::Shot;
        changes += e->kind == Ev::Applied;
    }
    QStringList fine;
    for (const auto &r : rows)
        if (r.pilot >= 0 && r.score() == 0 && r.rec && !r.neverSeen() && !r.noData())
            fine << r.rec->channels.join(QStringLiteral(" → "));
    const QString worstTxt = !worst ? QStringLiteral("–")
                                    : T::tr("Pilot %1 (%2) · %3 dB")
                                          .arg(worst->pilot + 1)
                                          .arg(worst->rec->channels.join(QStringLiteral(" → ")))
                                          .arg(worst->rec->health.quality, 0, 'f', 0);
    return QStringLiteral("<div class=\"cards\">") + card(T::tr("Worst video"), worstTxt) +
           card(T::tr("Weak video episodes"), QString::number(shots)) +
           card(T::tr("Channel changes"), QString::number(changes)) +
           card(T::tr("No trouble"), fine.isEmpty() ? QStringLiteral("–") : fine.join(QStringLiteral(", "))) +
           QStringLiteral("</div>");
}

QString raceSection(const Ctx &c, const QVector<racerec::Row> &rows) {
    const QVector<const Event *> all = raceEvents(c, -1, true);
    const QDateTime end = all.isEmpty() ? c.race.start : all.back()->when;
    int sweeps = 0;
    for (const Event *e : all) sweeps = std::max(sweeps, e->sweep);
    QStringList first;
    for (const auto &p : c.race.pilots) first << p.channels.value(0);
    const QString date = QLocale().toString(c.race.start.date(), QLocale::LongFormat);
    const int n = int(c.race.pilots.size());
    const QString sub = T::tr("%1 – %2 (%3) · %n pilot(s) on %4 · %5 sweeps", nullptr, n)
                            .arg(clock(c.race.start), clock(end), duration(c.race.start.secsTo(end)),
                                 first.join(QStringLiteral(", ")))
                            .arg(sweeps);
    QString h = QStringLiteral("<section><h1>%1</h1><p class=\"sub\">%2</p>")
                    .arg(esc(T::tr("Race %1 · %2").arg(c.race.no).arg(date)), esc(sub));
    h += cards(c, rows);
    for (const auto &r : rows)
        if (r.pilot >= 0) h += pilotSection(c, r);
    h += QStringLiteral("<details><summary>%1</summary>%2</details>")
             .arg(esc(T::tr("Timeline (%n event(s))", nullptr, int(all.size()))), eventTable(c, all, true));
    return h + QStringLiteral("</section>");
}
}  // namespace

QString html(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
             const QVector<racerec::Episode> &episodes, int race) {
    QString body;
    for (int i = races.size() - 1; i >= 0; i--) {  // la ultima primero
        const racerec::Race &r = races[i];
        if (race != 0 && r.no != race) continue;
        body += raceSection(Ctx{r, events, episodes}, racerec::rows(races, events, r.no));
    }
    return QStringLiteral("<!DOCTYPE html>\n<html lang=\"%1\"><head><meta charset=\"utf-8\">"
                          "<meta name=\"viewport\" content=\"width=device-width\"><title>%2</title><style>%3</style>"
                          "</head><body><main>%4</main></body></html>\n")
        .arg(QLocale().bcp47Name(), esc(T::tr("Race report") + QStringLiteral(" · ") + QLatin1String(kAppName)),
             QLatin1String(kStyle), body);
}

}  // namespace racereport
