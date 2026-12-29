#include "pilot_delegate.h"
#include "pilot_card.h"

#include <QPainter>
#include <QPainterPath>

namespace {
constexpr int kGap = 3, kPad = 8, kBar = 4;  // entre tarjetas, dentro de la tarjeta, alto de la barra

QColor snrColour(double snrDb) {
    switch (pilotcard::snrLevel(snrDb)) {
    case pilotcard::Snr::Good: return goodColour();
    case pilotcard::Snr::Fair: return warnColour();
    case pilotcard::Snr::Poor: break;
    }
    return badColour();
}

// fondo y borde: lo que se ve (WatchingRole), con el color de seleccion y el borde grueso; al pasar el raton, el borde
// algo mas marcado. La seleccion de la lista no se pinta: era la del ultimo clic, y no decia que se veia (tras elegir
// en el canal manual seguia en el piloto de antes)
void drawCard(QPainter *p, const QRectF &card, const QStyleOptionViewItem &opt, bool watching) {
    const QPalette &pal = opt.palette;
    const bool hover = opt.state & QStyle::State_MouseOver;
    QPainterPath path;
    path.addRoundedRect(card, 6, 6);
    p->fillPath(path, watching ? withAlpha(pal.color(QPalette::Highlight), 45) : pal.color(QPalette::AlternateBase));
    p->setPen(QPen(watching || hover ? pal.color(QPalette::Highlight) : pal.color(QPalette::Mid), watching ? 2 : 1));
    p->drawPath(path);
}

// viendolo: un triangulo de reproducir delante del titulo; devuelve lo que queda de la linea para el titulo
QRectF drawWatchMark(QPainter *p, const QRectF &line, bool watching, const QColor &c) {
    if (!watching) return line;
    const double h = 8, y = line.center().y();
    const QPointF tri[3] = {{line.left(), y - h / 2}, {line.left() + h * 0.85, y}, {line.left(), y + h / 2}};
    p->setPen(Qt::NoPen);
    p->setBrush(c);
    p->drawPolygon(tri, 3);
    return line.adjusted(h + 4, 0, 0, 0);
}

// barra de SNR: fondo apagado y la parte llena del color de su nivel
void drawSnrBar(QPainter *p, const QRectF &bar, double snrDb, const QPalette &pal) {
    p->setPen(Qt::NoPen);
    p->setBrush(withAlpha(pal.color(QPalette::Text), 30));
    p->drawRoundedRect(bar, kBar / 2.0, kBar / 2.0);
    QRectF fill = bar;
    fill.setWidth(bar.width() * pilotcard::snrFill(snrDb));
    p->setBrush(snrColour(snrDb));
    p->drawRoundedRect(fill, kBar / 2.0, kBar / 2.0);
}

// una chincheta pequena: la cabeza redonda y la punta hacia abajo a la izquierda
void drawPin(QPainter *p, const QPointF &head, const QColor &c) {
    p->setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(head, head + QPointF(-5, 6));
    p->setPen(Qt::NoPen);
    p->setBrush(c);
    p->drawEllipse(head, 3.5, 3.5);
}
}  // namespace

void PilotDelegate::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const QPalette &pal = opt.palette;
    const QRectF card = QRectF(opt.rect).adjusted(kGap, kGap, -kGap, -kGap);
    const bool watching = index.data(WatchingRole).toBool();
    drawCard(p, card, opt, watching);
    if (index.data(PinnedRole).toBool()) {
        paintPinned(p, opt, index, card);
        p->restore();
        return;
    }

    const bool digital = index.data(DigitalRole).toBool();
    const double snr = index.data(SnrRole).toDouble();
    const QRectF in = card.adjusted(kPad, kPad - 2, -kPad, -kPad);
    QFont title = opt.font;
    title.setBold(true);
    title.setItalic(digital);
    const QFontMetrics tm(title), dm(opt.font);
    const QString snrText = QStringLiteral("%1 dB").arg(snr, 0, 'f', 1);
    QRectF line(in.left(), in.top(), in.width(), tm.height());
    p->setFont(title);
    p->setPen(digital ? pal.color(QPalette::PlaceholderText) : snrColour(snr));
    p->drawText(line, Qt::AlignRight | Qt::AlignVCenter, snrText);
    p->setPen(pal.color(QPalette::Text));
    const QRectF titleRect = drawWatchMark(p, line, watching, pal.color(QPalette::Highlight))
                                 .adjusted(0, 0, -tm.horizontalAdvance(snrText) - kPad, 0);
    p->setPen(pal.color(QPalette::Text));
    p->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                tm.elidedText(index.data(TitleRole).toString(), Qt::ElideRight, int(titleRect.width())));

    line.translate(0, tm.height());
    line.setHeight(dm.height());
    p->setFont(opt.font);
    p->setPen(pal.color(QPalette::PlaceholderText));
    p->drawText(line, Qt::AlignLeft | Qt::AlignVCenter,
                dm.elidedText(index.data(DetailRole).toString(), Qt::ElideRight, int(line.width())));

    // digital: no hay video analogico que juzgar con kLowSnrDb y kGoodSnrDb; sin barra ni color
    if (!digital) drawSnrBar(p, QRectF(in.left(), in.bottom() - kBar, in.width(), kBar), snr, pal);
    p->restore();
}

// Un canal fijado: franja del color de su tipo a la izquierda, canal y MHz con el tipo, y a la derecha la SNR si se
// esta viendo o la chincheta
void PilotDelegate::paintPinned(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index,
                                const QRectF &card) const {
    const QPalette &pal = opt.palette;
    const bool hdzero = index.data(DigitalRole).toBool();
    const QColor type = hdzero ? kHdzColour : kAnalogColour;
    p->setPen(Qt::NoPen);
    p->setBrush(type);
    p->drawRoundedRect(QRectF(card.left() + 3, card.top() + 5, 3, card.height() - 10), 1.5, 1.5);
    const QRectF in = card.adjusted(kPad + 4, kPad - 2, -kPad, -kPad + 2);
    QFont title = opt.font;
    title.setBold(true);
    const QFontMetrics tm(title), dm(opt.font);
    QRectF line(in.left(), in.top(), in.width(), tm.height());
    const QVariant snr = index.data(SnrRole);
    QString right;
    if (snr.isValid()) {  // viendolo: la SNR de ahora, como un piloto
        right = QStringLiteral("%1 dB").arg(snr.toDouble(), 0, 'f', 1);
        p->setFont(title);
        p->setPen(hdzero ? pal.color(QPalette::PlaceholderText) : snrColour(snr.toDouble()));
        p->drawText(line, Qt::AlignRight | Qt::AlignVCenter, right);
    } else {
        drawPin(p, QPointF(line.right() - 4, line.center().y() + 1), pal.color(QPalette::PlaceholderText));
        right = QStringLiteral("00");
    }
    const QRectF titleRect = drawWatchMark(p, line, index.data(WatchingRole).toBool(), pal.color(QPalette::Highlight));
    p->setFont(title);
    p->setPen(pal.color(QPalette::Text));
    p->drawText(titleRect.adjusted(0, 0, -tm.horizontalAdvance(right) - kPad, 0), Qt::AlignLeft | Qt::AlignVCenter,
                index.data(TitleRole).toString());
    line.translate(0, tm.height());
    line.setHeight(dm.height());
    p->setFont(opt.font);
    p->setPen(pal.color(QPalette::PlaceholderText));
    p->drawText(line, Qt::AlignLeft | Qt::AlignVCenter,
                dm.elidedText(index.data(DetailRole).toString(), Qt::ElideRight, int(line.width())));
}

QSize PilotDelegate::sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &index) const {
    QFont title = opt.font;
    title.setBold(true);
    const int bar = index.data(PinnedRole).toBool() ? 0 : kBar + 4;  // un fijado no tiene barra de SNR
    const int h = QFontMetrics(title).height() + QFontMetrics(opt.font).height() + bar + 2 * kPad + 2 * kGap;
    return {opt.rect.width(), h};
}
