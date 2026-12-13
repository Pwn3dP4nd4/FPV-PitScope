#include "card.h"
#include "analyzer_style.h"

#include <QLabel>
#include <QPainter>

Card::Card(Tone tone, QWidget *parent) : QWidget(parent), tone_(tone) {}

void Card::setTone(Tone tone) {
    if (tone == tone_) return;
    tone_ = tone;
    update();
}

void Card::paintEvent(QPaintEvent *) {
    const QPalette pal = palette();
    QColor edge = pal.color(QPalette::Mid);
    int tint = 0;  // el color de un resultado, translucido: el texto de encima se lee con cualquier tema
    switch (tone_) {
    case Tone::Neutral: break;
    case Tone::Accent: edge = pal.color(QPalette::Highlight); break;
    case Tone::Good: edge = goodColour(); tint = 45; break;
    case Tone::Warn: edge = warnColour(); tint = 45; break;
    case Tone::Bad: edge = badColour(); tint = 45; break;
    }
    const double pen = tone_ == Tone::Neutral ? 1 : 2;
    const QRectF box = QRectF(rect()).adjusted(pen / 2, pen / 2, -pen / 2, -pen / 2);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.color(QPalette::Base));
    p.drawRoundedRect(box, 8, 8);
    p.setPen(QPen(edge, pen));
    p.setBrush(withAlpha(edge, tint));
    p.drawRoundedRect(box, 8, 8);
}

QLabel *makeHeading(double scale) {
    auto *l = new QLabel;
    QFont f = l->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * scale);
    l->setFont(f);
    l->setWordWrap(true);
    return l;
}
