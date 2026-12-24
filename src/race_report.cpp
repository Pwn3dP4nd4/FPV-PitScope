#include "race_report.h"

#include "app_name.h"
#include "paper.h"
#include "race_chart.h"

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
    const ImageSrc &imageSrc;  // vacio: las imagenes, dentro
    // en papel (racereport::pdf), donde van las figuras: el HTML solo dice cual va en cada sitio, y es el sencillo que
    // entiende QTextDocument (sin rejillas ni apartados plegables). nullptr: la pagina web
    QVector<paper::Figure> *figures = nullptr;
    double spanS = 1;                   // lo que abarcan las graficas de SNR (s desde la salida)
    racechart::Scale scale{};           // la de todas sus graficas
    QVector<racechart::Trace> traces{};  // uno por piloto, en su orden

    bool paper() const { return figures != nullptr; }
    double chartWidth() const { return paper() ? paper::kWidth : 900; }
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
.laps{width:auto}.laps td{padding-right:22px}.laps .tag{margin-right:4px}
.lost h3,.scroll+.legend+div h3{margin:2px 0 6px;font-size:15px}.lost table{width:auto}.lost td{padding-right:28px}
.lost td:first-child{width:auto}
svg.chart{width:100%;height:auto;display:block;font:11px "Segoe UI",system-ui,sans-serif}
svg.chart .name{font-weight:600}svg.chart .dim{opacity:.12}svg.key{width:22px;height:12px;flex:none}
.legend{display:flex;flex-wrap:wrap;gap:4px 18px;margin:2px 0 14px;font-size:12.5px;color:#444c56}
.legend>*{display:inline-flex;align-items:center;gap:6px}
.legend button{font:inherit;color:#1f2328;font-weight:600;background:none;border:0;padding:0;cursor:pointer}
.legend button.off{opacity:.4}
.all{background:#fff;border:1px solid #e1e4e8;border-radius:10px;padding:14px 16px 4px;margin:0 0 14px}
.all h2{font-size:16px;margin:0 0 8px}.scroll{overflow-x:auto}
table.cmp th{font-weight:500;font-size:12.5px;color:#636c76;text-align:left;padding:5px 8px}
table.cmp td{white-space:nowrap;border-top:1px solid #eef0f2}table.cmp td:first-child{width:auto;font-weight:600}
table.cmp svg.key{margin-right:6px}
#tip{position:fixed;z-index:8;pointer-events:none;background:#fff;border:1px solid #d0d7de;border-radius:8px;
  padding:6px 10px;font-size:12.5px;box-shadow:0 4px 14px rgba(0,0,0,.14)}#tip[hidden]{display:none}
#tip div{display:flex;gap:6px;align-items:center}#tip i{width:14px;border-top:3px solid}#tip b{min-width:42px}

@media (max-width:640px){main{padding:18px 12px 28px}.cards{grid-template-columns:repeat(2,1fr)}
.ep{grid-template-columns:1fr}.scroll svg.chart{min-width:600px}}
@media print{*{print-color-adjust:exact;-webkit-print-color-adjust:exact}body{background:#fff}main{padding:0}
.ep,.all,svg.chart,tr{break-inside:avoid}summary{break-after:avoid}section+section{break-before:page}
summary::before{display:none}#zoomed,#tip{display:none}}
)";

// una imagen (img.zoom), en grande al hacer clic: la misma de la pagina, sin repetirla (cada una son ~60 KB); con un
// clic o Esc se cierra
const char *kScript = R"(
const z=document.getElementById('zoomed'),zi=z.querySelector('img'),zp=z.querySelector('p');
document.addEventListener('click',e=>{const t=e.target;
  if(t.classList.contains('zoom')){zi.src=t.src;zp.textContent=t.alt;z.hidden=false;}
  else if(!z.hidden&&z.contains(t))z.hidden=true;});
document.addEventListener('keydown',e=>{if(e.key==='Escape')z.hidden=true;});
// al imprimir, los apartados cerrados tambien
addEventListener('beforeprint',()=>document.querySelectorAll('details').forEach(d=>d.open=true));
// en cada grafica, al pasar el raton: el tiempo y la SNR de cada piloto en ese momento
const tip=document.getElementById('tip');
const time=t=>{t=Math.round(t);const p=n=>String(n).padStart(2,'0'),h=Math.floor(t/3600);
  return '+'+(h?h+':'+p(Math.floor(t/60)%60):Math.floor(t/60))+':'+p(t%60);};
document.querySelectorAll('svg.chart').forEach(s=>{
  const d=Object.fromEntries(Object.entries(s.dataset).map(([k,v])=>[k,+v]));
  const lines=[...s.querySelectorAll('polyline.snr')].map(l=>({l,pts:[...l.points].map(p=>[p.x,p.y])}));
  const cross=document.createElementNS('http://www.w3.org/2000/svg','line');
  cross.setAttribute('stroke','#8c959f');cross.setAttribute('y1',d.t);cross.setAttribute('y2',d.b);
  cross.style.display='none';s.append(cross);
  const hide=()=>{tip.hidden=true;cross.style.display='none';};
  s.addEventListener('pointerleave',hide);
  const show=e=>{
    const r=s.getBoundingClientRect(),x=(e.clientX-r.left)*s.viewBox.baseVal.width/r.width,best=new Map();
    for(const {l,pts} of lines)for(const p of pts){const k=l.dataset.pilot,o=Math.abs(p[0]-x);
      if(o<20&&!l.classList.contains('dim')&&(!best.has(k)||o<best.get(k).o))best.set(k,{o,l,p});}
    if(!best.size)return hide();
    const rows=[...best.values()].sort((a,b)=>a.p[1]-b.p[1]),near=rows.reduce((a,b)=>b.o<a.o?b:a).p[0];
    cross.setAttribute('x1',near);cross.setAttribute('x2',near);cross.style.display='';
    tip.replaceChildren(time((near-d.l)/(d.r-d.l)*d.span),...rows.map(({l,p})=>{
      const row=document.createElement('div'),i=document.createElement('i'),b=document.createElement('b');
      i.style.borderColor=l.getAttribute('stroke');
      b.textContent=Math.round((d.b-p[1])/(d.b-d.t)*d.max)+' dB';row.append(i,b,l.dataset.name);return row;}));
    tip.hidden=false;
    tip.style.left=Math.max(4,Math.min(e.clientX+14,innerWidth-tip.offsetWidth-8))+'px';
    tip.style.top=Math.max(4,e.clientY-tip.offsetHeight-12)+'px';};
  s.addEventListener('pointermove',show);s.addEventListener('pointerdown',show);});
// en la de todos, un clic en un nombre deja solo su linea; otro, todas
document.addEventListener('click',e=>{const b=e.target.closest('.legend button');if(!b)return;
  const all=b.closest('.all'),bs=[...all.querySelectorAll('.legend button')],
        solo=!b.classList.contains('on');
  bs.forEach(x=>{x.classList.toggle('on',solo&&x===b);x.classList.toggle('off',solo&&x!==b);});
  all.querySelectorAll('polyline.snr').forEach(l=>l.classList.toggle('dim',solo&&l.dataset.pilot!==b.dataset.pilot));});
)";

// en papel: lo que entiende QTextDocument (ni rejillas, ni bordes redondeados, ni margenes en las etiquetas)
const char *kPaperStyle = R"(
body{color:#1f2328}
h1{font-size:21px;font-weight:600;margin:0}
h2{font-size:15px;font-weight:600;margin-top:20px;margin-bottom:4px}
h3{font-size:13px;font-weight:600;margin-top:12px;margin-bottom:2px}
p{margin-top:0;margin-bottom:5px}
.sub,.stats,.rel,.dur,.l{color:#636c76}.sub{margin-bottom:12px}
.note,.rel,.l,.legend{font-size:11px}.note{color:#636c76}.dur{font-weight:400}
.v{font-size:15px;font-weight:600}
.bad{background-color:#fdecea;color:#b42318}.warn{background-color:#fff4dc;color:#8a5a00}
.chg{background-color:#e7f0fd;color:#1a5fb4}.ok{background-color:#e8f6ec;color:#1e7a3c}
.none{background-color:#eef0f2;color:#636c76}.tag{font-size:11px;font-weight:500}
th{font-size:11px;font-weight:500;color:#636c76;text-align:left}
td{border-top:1px solid #e1e4e8}
.plain td{border-top:0px}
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

// cuando acaba un empeoramiento (s desde la salida): el que no se recupero, al final de la carrera
double episodeEndS(const Ctx &c, const racerec::Episode &e) { return e.end.isValid() ? e.endS : c.spanS; }

// sus cortes (racerec::dropouts), con los cambios de canal que se le han aplicado
QVector<racerec::Gap> gapsOf(const Ctx &c, int pilot) {
    QVector<double> moves;
    for (const Event *e : raceEvents(c, pilot, false))
        if (e->kind == Ev::Applied) moves << e->raceS;
    return racerec::dropouts(c.race.pilots[pilot], moves);
}

// sus empeoramientos (pilot -1: los de todos), tengan imagen o no: la foto (Ev::Shot) no siempre llega, y con el
// ESP32-C5 no la hay
int episodesOf(const Ctx &c, int pilot) {
    return int(std::count_if(c.episodes.begin(), c.episodes.end(), [&](const racerec::Episode &e) {
        return e.race == c.race.no && (pilot < 0 || e.pilot == pilot);
    }));
}

// ha tenido algun problema: un grave o un aviso, no se le vio, un corte o un empeoramiento
bool troubled(const Ctx &c, const racerec::Row &r) {
    return r.score() > 0 || episodesOf(c, r.pilot) > 0 || !gapsOf(c, r.pilot).isEmpty();
}

QDateTime at(const Ctx &c, double s) { return c.race.start.addMSecs(qint64(s * 1000)); }

QString tag(const char *cls, const QString &text) {
    return QStringLiteral("<span class=\"tag %1\">%2</span>").arg(QLatin1String(cls), esc(text));
}

// ---- lo que cambia entre la pagina y el papel ----
// una grafica o la muestra de una clave: en la pagina, dibujada ahi mismo; en papel, aparte (paper::Figure)
QString figure(const Ctx &c, const racechart::Scene &s, const char *cls, const QString &label = QString()) {
    if (!c.paper()) return racechart::svg(s, QLatin1String(cls), label);
    *c.figures << s;
    return paper::figureTag(int(c.figures->size()) - 1, s.size);
}

// un apartado: en la pagina se pliega; en papel, su titulo y todo a la vista. inner: dentro de otro; extra: sus
// etiquetas, junto al titulo
QString fold(const Ctx &c, bool open, bool inner, const QString &title, const QString &content,
             const QString &extra = QString()) {
    if (c.paper()) return QStringLiteral("<h%1>%2</h%1>%3%4").arg(inner ? 3 : 2).arg(title, extra, content);
    return QStringLiteral("<details%1%2><summary>%3</summary>%4</details>")
        .arg(inner ? QStringLiteral(" class=\"inner\"") : QString(), open ? QStringLiteral(" open") : QString(),
             extra.isEmpty() ? title : title + QLatin1Char(' ') + extra, content);
}

// una tabla a lo ancho; en papel, sus medidas van como atributos
QString table(const Ctx &c, const char *cls, const QString &rows) {
    return QStringLiteral("<table class=\"%1\"%2>%3</table>")
        .arg(QLatin1String(cls),
             c.paper() ? QStringLiteral(" width=\"100%\" cellspacing=\"0\" cellpadding=\"4\"") : QString(), rows);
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
    QString h;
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
        h += QStringLiteral("<tr%4><td%5>%1<br><span class=\"rel\">+%2</span></td><td>%3</td></tr>")
                 .arg(clock(from != e->raceS ? at(c, from) : e->when), raceTime(from), what, title,
                      c.paper() ? QStringLiteral(" width=\"70\"") : QString());
    }
    return table(c, "events", h);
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
    const QString what =
        QStringLiteral("<h3>%1%2</h3><p class=\"rel\">%3</p><p>%4</p><p class=\"note\">%5</p>")
            .arg(esc(T::tr("Weak video")), span.isEmpty() ? QString() : QStringLiteral(" · ") + span, esc(rel), worst,
                 esc(T::tr("What the adapter received in the pits, not what the pilot saw in the goggles.")));
    if (c.paper()) {
        const QImage img = QImage::fromData(shot.jpeg, "JPG");
        constexpr double kPhotoW = 180;
        const QSizeF size = img.isNull() ? QSizeF(kPhotoW, 0) : QSizeF(kPhotoW, kPhotoW * img.height() / img.width());
        *c.figures << img;
        return QStringLiteral("<table class=\"plain\" width=\"100%\"><tr><td width=\"%1\">%2</td><td>%3</td></tr></table>")
            .arg(qRound(kPhotoW) + 14)
            .arg(paper::figureTag(int(c.figures->size()) - 1, size), what);
    }
    // ya guardada al lado (los datos exportados): enlazada; si no, dentro
    const QString src = c.imageSrc
                            ? esc(c.imageSrc(shot))
                            : QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(shot.jpeg.toBase64());
    return QStringLiteral("<div class=\"ep\"><img class=\"zoom\" src=\"%1\" alt=\"%2\" title=\"%3\">"
                          "<div>%4</div></div>")
        .arg(src, esc(caption), esc(T::tr("Click to enlarge")), what);
}

// ---- graficas de SNR (src/race_chart.h) ----
// lo que se dibuja de cada piloto
QVector<racechart::Trace> tracesOf(const Ctx &c) {
    QVector<racechart::Trace> out;
    for (int i = 0; i < c.race.pilots.size(); i++) {
        racechart::Trace t{i, pilotName(c.race, i), c.race.pilots[i].samples, {}, {}};
        for (const auto &e : c.episodes)
            if (e.race == c.race.no && e.pilot == i) t.weak << racechart::Span{e.startS, episodeEndS(c, e)};
        for (const racerec::Gap &g : gapsOf(c, i)) t.gaps << racechart::Span{g.fromS, g.toS};
        out << t;
    }
    return out;
}

constexpr int kPaperKeys = 3;  // claves por fila de la leyenda, en papel

// la grafica y, debajo, que es cada cosa. En la de todos (names), los nombres son botones: dejan solo su linea
QString chartBlock(const Ctx &c, const racechart::Chart &chart, const QString &label, bool names) {
    QString keys;
    int n = 0;
    for (const racechart::Key &k : chart.legend) {
        const QString in = figure(c, k.swatch, "key") + (c.paper() ? QStringLiteral("&nbsp;") : QString()) + esc(k.text);
        if (c.paper())  // en columnas: seguidas, una clave se partia entre dos lineas
            keys += QStringLiteral("%1<td width=\"33%\">%2</td>")
                        .arg(n > 0 && n % kPaperKeys == 0 ? QStringLiteral("</tr><tr>") : QString(), in);
        else if (names && k.pilot >= 0)
            keys += QStringLiteral("<button type=\"button\" data-pilot=\"%1\">%2</button>").arg(k.pilot).arg(in);
        else keys += QStringLiteral("<span>%1</span>").arg(in);
        n++;
    }
    const QString pic = figure(c, chart.scene, "chart", label);
    if (c.paper())
        return QStringLiteral("<p>%1</p><table class=\"plain legend\" width=\"100%\"><tr>%2</tr></table><p></p>").arg(pic, keys);
    return QStringLiteral("<div class=\"scroll\">%1</div><div class=\"legend\">%2</div>").arg(pic, keys);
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
    return QStringLiteral("<div class=\"lost\"><h3>%1</h3>%2<p class=\"note\">%3</p></div>")
        .arg(esc(T::tr("Pilot not seen: %n time(s), %1 in total", nullptr, n).arg(duration(total))), table(c, "gaps", rows),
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

// weak: sus empeoramientos; shots, lost: sus eventos Shot y Lost (avisos con su propia etiqueta); gaps: sus cortes
QString pilotTags(const racerec::Row &r, int weak, int shots, int gaps, int lost) {
    if (r.noData()) return tag("none", T::tr("no data"));
    QString t;
    if (r.neverSeen()) t += tag("bad", T::tr("never seen"));
    if (r.rec && race::maybeHot(r.rec->health))
        t += tag("warn", kThermometer + QLatin1Char(' ') + T::tr("off channel"));
    if (r.n[0]) t += tag("bad", T::tr("%n serious", nullptr, r.n[0]));
    if (weak) t += tag("warn", T::tr("%n weak video(s)", nullptr, weak));
    if (gaps) t += tag("warn", T::tr("%n dropout(s)", nullptr, gaps));
    if (r.n[1] > shots + lost) t += tag("warn", T::tr("%n warning(s)", nullptr, r.n[1] - shots - lost));
    if (r.n[2]) t += tag("chg", T::tr("%n change(s)", nullptr, r.n[2]));
    return t.isEmpty() ? tag("ok", T::tr("no trouble")) : t;
}

// "32.50 s", "1:05.20"
QString lapTime(double s) {
    const int minutes = int(s) / 60;
    const QString sec = QLocale().toString(s - minutes * 60, 'f', 2);
    if (minutes == 0) return T::tr("%1 s").arg(sec);
    return QStringLiteral("%1:%2").arg(minutes).arg(sec, 5, QLatin1Char('0'));
}

// sus vueltas (de RotorHazard) y como llego su video en cada una; vacio sin ellas
QString lapBlock(const Ctx &c, int pilot, const QVector<racerec::Gap> &gaps) {
    const racerec::Pilot &p = c.race.pilots[pilot];
    if (p.laps.isEmpty()) return QString();
    QVector<racerec::LapVideo> video;
    for (const racerec::Lap &l : p.laps) video << racerec::lapVideo(p, l, gaps);
    const racerec::LapPicks picks = racerec::pickLaps(p.laps, video);
    QString body = QStringLiteral("<tr>");
    for (const QString &x : {T::tr("Lap"), T::tr("Time"), T::tr("SNR usual / low"), T::tr("Good video"), QString()})
        body += QStringLiteral("<th>%1</th>").arg(esc(x));
    body += QStringLiteral("</tr>");
    for (int i = 0; i < p.laps.size(); i++) {
        const racerec::Lap &l = p.laps[i];
        const racerec::LapVideo &v = video[i];
        const QString rating =
            v.rated() ? QStringLiteral("<td>%1 / %2 dB</td><td>%3</td>")
                            .arg(v.snrMed, 0, 'f', 0).arg(v.snrLow, 0, 'f', 0)
                            .arg(esc(T::tr("%1 %").arg(v.goodPercent)))
                      : QStringLiteral("<td colspan=\"2\" class=\"rel\">%1</td>")
                            .arg(esc(T::tr("few data (%1)").arg(v.measured)));
        QStringList notes;
        if (i == picks.best) notes << tag("ok", T::tr("best lap"));
        if (i == picks.worst) notes << tag("warn", T::tr("worst video"));
        if (v.unseenS > 0) notes << tag("warn", T::tr("not seen for %1").arg(duration(v.unseenS)));
        if (v.intruder) notes << tag("warn", T::tr("intruder"));
        body += QStringLiteral("<tr><td>%1</td><td>%2</td>%3<td>%4</td></tr>")
                    .arg(l.number == 0 ? esc(T::tr("Start")) : QString::number(l.number), esc(lapTime(l.timeS)), rating,
                         notes.join(c.paper() ? QStringLiteral(" &nbsp; ") : QStringLiteral(" ")));
    }
    const QString rows = table(c, "cmp laps", body);
    return QStringLiteral("<div><h3>%1</h3>%2<p class=\"note\">%3</p></div>")
        .arg(esc(T::tr("Laps")), c.paper() ? rows : QStringLiteral("<div class=\"scroll\">%1</div>").arg(rows),
             esc(T::tr("Lap times from RotorHazard. The video is what the adapter received in the pits; laps with "
                       "fewer than %1 measurements are not rated.").arg(racerec::kMinLapSamples)));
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
    QString tags = pilotTags(r, std::max(episodesOf(c, r.pilot), int(shots.size())), int(shots.size()), int(gaps.size()), lost);
    if (c.paper())  // debajo del titulo; QTextDocument no deja espacio alrededor
        tags = QStringLiteral("<p>%1</p>").arg(tags.replace(QStringLiteral("\">"), QStringLiteral("\">&nbsp;"))
                                                   .replace(QStringLiteral("</span>"), QStringLiteral("&nbsp;</span> ")));
    QString h;
    if (r.neverSeen())
        h += QStringLiteral("<p class=\"stats\">%1</p>")
                 .arg(esc(T::tr("Not seen in any of the %1 sweeps: its VTX was off, on another channel or out of "
                                "reach of the adapter.").arg(r.rec->health.sweeps)));
    if (r.rec && r.rec->health.seen > 0)
        h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(statsLine(r.rec->health)));
    if (hot) h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(driftLine(r.rec->health)));
    if (const double last = lastSeenS(c.race.pilots[r.pilot]); last >= 0)
        h += QStringLiteral("<p class=\"stats\">%1</p>")
                 .arg(esc(T::tr("Last seen %1 (+%2).").arg(clock(at(c, last)), raceTime(last))));
    if (const QString m = movesLine(c, r.pilot); !m.isEmpty())
        h += QStringLiteral("<p class=\"stats\">%1</p>").arg(esc(m));
    if (racechart::measured(c.traces[r.pilot].samples))
        h += chartBlock(c, racechart::pilotChart(c.traces[r.pilot], c.scale, c.chartWidth()),
                        T::tr("SNR at each sweep"), false);
    h += lapBlock(c, r.pilot, gaps);
    for (const Event *s : shots) h += episodeBlock(c, *s);
    h += dropoutBlock(c, r.pilot, gaps);
    if (!others.isEmpty())
        h += fold(c, false, true, esc(T::tr("Events (%1)").arg(others.size())), eventTable(c, others, false));
    return fold(c, troubled(c, r) || hot, false, esc(pilotName(c.race, r.pilot)), h, tags);
}

QString card(const Ctx &c, const QString &label, const QString &value) {
    if (c.paper())
        return QStringLiteral("<td width=\"25%\"><p class=\"l\">%1</p><p class=\"v\">%2</p></td>").arg(esc(label), esc(value));
    return QStringLiteral("<div class=\"card\"><div class=\"l\">%1</div><div class=\"v\">%2</div></div>")
        .arg(esc(label), esc(value));
}

// en una tarjeta, de quien es algo de este canal: "Bea (R6)"; sin nombre basta el canal
QString withName(const racerec::Pilot &p, const QString &channel) {
    return p.name.isEmpty() ? channel : QStringLiteral("%1 (%2)").arg(p.name, channel);
}

// de un vistazo: peor video, empeoramientos, cambios y los que no han tenido problemas
QString cards(const Ctx &c, const QVector<racerec::Row> &rows) {
    // el peor video: el primero de los que han tenido problemas y se han visto (rows: del peor al mejor). Si nadie
    // los ha tenido, nadie (medido: el de menos calidad salia a la vez de peor y entre los sin problemas)
    const racerec::Row *worst = nullptr;
    for (const auto &r : rows)
        if (!worst && r.pilot >= 0 && troubled(c, r) && r.rec && r.rec->health.seen > 0) worst = &r;
    QMap<int, QString> moves;  // los cambios de canal para la carrera siguiente, por piloto: "R2 → R5"
    for (const Event *e : raceEvents(c, -1, true)) {
        if (e->kind == Ev::Move && !e->to.isEmpty()) 
            moves[e->pilot] = withName(c.race.pilots.value(e->pilot), e->channel + QStringLiteral(" → ") + e->to);
    }
    const QStringList next = moves.values();
    QStringList fine;
    for (const auto &r : rows)
        if (r.pilot >= 0 && r.rec && !r.noData() && !troubled(c, r))
            fine << withName(*r.rec, r.rec->channels.join(QStringLiteral(" → ")));
    const QString worstTxt = !worst ? QStringLiteral("–")
                                    : T::tr("%1 (%2) · %3 dB")
                                          .arg(racerec::pilotName(*worst->rec, worst->pilot))
                                          .arg(worst->rec->channels.join(QStringLiteral(" → ")))
                                          .arg(worst->rec->health.quality, 0, 'f', 0);
    const QString none = QStringLiteral("–"), sep = QStringLiteral(", ");
    const QString all = card(c, T::tr("Worst video"), worstTxt) +
                        card(c, T::tr("Weak video episodes"), QString::number(episodesOf(c, -1))) +
                        card(c, T::tr("For the next race"), next.isEmpty() ? none : next.join(sep)) +
                        card(c, T::tr("No trouble"), fine.isEmpty() ? none : fine.join(sep));
    if (c.paper()) return table(c, "cards", QStringLiteral("<tr>") + all + QStringLiteral("</tr>"));
    return QStringLiteral("<div class=\"cards\">") + all + QStringLiteral("</div>");
}

// ---- todos los pilotos juntos ----
// en que parte de los barridos en que se midio su video llego bien: ni flojo ni con otro encima; -1 si no se midio
int goodPercent(const racerec::Pilot &p) {
    int n = 0, good = 0;
    for (const auto &x : p.samples)
        if (x.seen && x.measured) {
            n++;
            good += racerec::goodVideo(x);
        }
    return n > 0 ? qRound(100.0 * good / n) : -1;
}

QString comparisonRow(const Ctx &c, const racerec::Row &r) {
    const racerec::Pilot &p = c.race.pilots[r.pilot];
    const race::ChannelHealth &h = p.health;
    QStringList cells;
    if (h.seen > 0) {
        int n = 0;
        double weak = 0;
        for (const auto &e : c.episodes)
            if (e.race == c.race.no && e.pilot == r.pilot) {
                n++;
                weak += episodeEndS(c, e) - e.startS;
            }
        const int good = goodPercent(p);
        cells << (good < 0 ? QStringLiteral("–") : T::tr("%1 %").arg(good))
              << QStringLiteral("%1 / %2 dB").arg(h.snr_med, 0, 'f', 0).arg(h.snr_low, 0, 'f', 0)
              << QStringLiteral("%1 dB").arg(h.quality, 0, 'f', 0)
              << (n == 0 ? QStringLiteral("–") : QStringLiteral("%1 · %2").arg(n).arg(duration(weak)))
              << T::tr("%1 %").arg(racerec::lostPercent(h))
              << T::tr("%1 %").arg(h.sweeps > 0 ? qRound(100.0 * h.intruders / h.sweeps) : 0);
    }
    QString out = QStringLiteral("<tr><td>%1 %2</td>")
                      .arg(figure(c, racechart::pilotSwatch(r.pilot), "key"), esc(pilotName(c.race, r.pilot)));
    if (cells.isEmpty())
        out += QStringLiteral("<td colspan=\"6\">%1</td>").arg(esc(r.noData() ? T::tr("no data") : T::tr("never seen")));
    for (const QString &x : cells) out += QStringLiteral("<td>%1</td>").arg(esc(x));
    return out + QStringLiteral("</tr>");
}

// para compararlos: la SNR de todos en una grafica (si se ha medido a mas de uno) y sus numeros en una tabla, del peor
// al mejor. Con un solo piloto, nada: ya lo dice su apartado
QString comparison(const Ctx &c, const QVector<racerec::Row> &rows) {
    if (c.race.pilots.size() < 2) return QString();
    QVector<racechart::Trace> seen;
    for (const auto &t : c.traces)
        if (racechart::measured(t.samples)) seen << t;
    const QString title = T::tr("All pilots");
    QString h = QStringLiteral("<h2>%1</h2>").arg(esc(title));
    if (seen.size() > 1)
        h += chartBlock(c, racechart::raceChart(seen, c.scale, c.chartWidth()), T::tr("SNR of all pilots"), true);
    QString body = QStringLiteral("<tr>");
    for (const QString &x : {T::tr("Pilot"), T::tr("Good video"), T::tr("SNR usual / low"), T::tr("Quality"),
                             T::tr("Weak video"), T::tr("Not seen"), T::tr("Intruders")})
        body += QStringLiteral("<th>%1</th>").arg(esc(x));
    body += QStringLiteral("</tr>");
    for (const auto &r : rows)
        if (r.pilot >= 0) body += comparisonRow(c, r);
    const QString numbers = table(c, "cmp", body);
    h += c.paper() ? numbers : QStringLiteral("<div class=\"scroll\">%1</div>").arg(numbers);
    h += QStringLiteral("<p class=\"note\">%1</p>")
             .arg(esc(T::tr("Good video: sweeps measured at %1 dB or more with nobody else on its channel.")
                          .arg(race::kLowSnrDb, 0, 'f', 0)));
    return c.paper() ? h : QStringLiteral("<div class=\"all\">%1</div>").arg(h);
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
QString daySummary(const QVector<racerec::Race> &all, const QVector<Event> &events, bool paper) {
    QVector<const racerec::Race *> races;
    for (const racerec::Race &r : all)
        if (r.anySeen()) races << &r;
    if (races.size() < 2) return QString();
    QString h = QStringLiteral("<section><h2>%1</h2><div class=\"scroll\">"
                                       "<table class=\"day\"%2><tr><th></th>")
                    .arg(esc(T::tr("Summary by channel")),
                         paper ? QStringLiteral(" cellspacing=\"0\" cellpadding=\"4\"") : QString());
    for (const racerec::Race *r : races) {
        const QString name = esc(T::tr("Race %1").arg(r->no));
        h += QStringLiteral("<th class=\"race\">%1<br><span class=\"rel\">%2</span></th>")
                 .arg(paper ? name : QStringLiteral("<a href=\"#race-%1\">%2</a>").arg(r->no).arg(name),
                      clock(r->start).left(5));
    }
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
    return h + QStringLiteral("</table></div></section>");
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
    QString h = QStringLiteral("<section id=\"race-%3\"><h1>%1</h1><p class=\"sub\">%2</p>")
                    .arg(esc(raceName(c.race) + QStringLiteral(" · ") + date), esc(sub))
                    .arg(c.race.no);
    h += cards(c, rows);
    h += comparison(c, rows);
    for (const auto &r : rows)
        if (r.pilot >= 0) h += pilotSection(c, r);
    h += fold(c, false, false, esc(T::tr("Timeline (%n event(s))", nullptr, int(all.size()))), eventTable(c, all, true));
    return h + QStringLiteral("</section>");
}
}  // namespace

namespace {
struct Report {
    QString title, body;
};
// el contenido, para la pagina (figures nullptr) o para el papel
Report build(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
             const QVector<racerec::Episode> &episodes, int race, const ImageSrc &imageSrc,
             QVector<paper::Figure> *figures) {
    bool first = true;
    Report out{T::tr("Race report") + QStringLiteral(" · ") + QLatin1String(kAppName),
               race == 0 ? daySummary(races, events, figures != nullptr) : QString()};
    for (int i = races.size() - 1; i >= 0; i--) {  // la ultima primero
        const racerec::Race &r = races[i];
        if (race != 0 && r.no != race) continue;
        // varias abiertas en el navegador
        if (race != 0) out.title = raceName(r) + QStringLiteral(" · ") + out.title;
        Ctx c{r, events, episodes, imageSrc, figures};
        c.spanS = chartSpan(r, raceEvents(c, -1, true));
        c.traces = tracesOf(c);
        c.scale = racechart::scaleOf(c.traces, c.spanS);
        QString section = raceSection(c, racerec::rows(races, events, r.no));
        if (c.paper()) section.remove(kThermometer + QLatin1Char(' '));  // en el PDF, un emoji sale como un cuadro
        if (c.paper() && !first)  // cada carrera, en su pagina (la primera, tras el resumen del dia)
            section.replace(QStringLiteral("<h1>"), QStringLiteral("<h1 style=\"page-break-before:always\">"));
        first = false;
        out.body += section;
    }
    return out;
}
}  // namespace

QString html(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
             const QVector<racerec::Episode> &episodes, int race, const ImageSrc &imageSrc) {
    const Report r = build(races, events, episodes, race, imageSrc, nullptr);
    return QStringLiteral("<!DOCTYPE html>\n<html lang=\"%1\"><head><meta charset=\"utf-8\">"
                          "<meta name=\"viewport\" content=\"width=device-width\"><title>%2</title><style>%3</style>"
                          "</head><body><main>%4</main><div id=\"zoomed\" hidden><img alt=\"\"><p></p></div>"
                          "<div id=\"tip\" hidden></div><script>%5</script></body></html>\n")
        .arg(QLocale().bcp47Name(), esc(r.title), QLatin1String(kStyle), r.body, QLatin1String(kScript));
}

QByteArray pdf(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
               const QVector<racerec::Episode> &episodes, int race) {
    paper::Document d;
    const Report r = build(races, events, episodes, race, {}, &d.figures);
    d.title = r.title;
    d.css = QLatin1String(kPaperStyle);
    d.body = r.body;
    return paper::pdf(d);
}

QString autosaveName(const racerec::Race &race) {
    return QStringLiteral("carrera-%1-%2").arg(race.start.toString(QStringLiteral("yyyyMMdd-HHmmss"))).arg(race.no);
}

QStringList savedReports(const QString &dir, const QStringList &others, int max) {
    QFileInfoList all = QDir(dir).entryInfoList({QStringLiteral("*.html"), QStringLiteral("*.pdf")}, QDir::Files);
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
