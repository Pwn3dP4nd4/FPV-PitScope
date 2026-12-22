#include "paper.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QPainter>
#include <QPalette>
#include <QPdfWriter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextObjectInterface>
#include <QTextTable>

#include <cmath>
#include <optional>

#include "app_name.h"

namespace paper {

namespace {
constexpr double kDpi = 96, kPageW = 210 / 25.4 * kDpi, kPageH = 297 / 25.4 * kDpi;
constexpr double kMarginX = (kPageW - kWidth) / 2, kMarginTop = 48, kMarginBottom = 60;
constexpr double kBodyH = kPageH - kMarginTop - kMarginBottom;
const QString kScheme = QStringLiteral("figure:");

// la figura de una imagen del documento; nada si no es una nuestra
std::optional<int> figureOf(const QTextFormat &f) {
    const QString name = f.toImageFormat().name();
    if (!name.startsWith(kScheme)) return std::nullopt;
    return name.mid(kScheme.size()).toInt();
}

// dibuja las figuras en lugar de las imagenes de QTextDocument, que las pasaria a pixeles
class Figures : public QObject, public QTextObjectInterface {
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)
public:
    Figures(const QVector<Figure> &figures, QObject *parent) : QObject(parent), figures_(figures) {}
    QSizeF intrinsicSize(QTextDocument *, int, const QTextFormat &f) override {
        const QTextImageFormat i = f.toImageFormat();
        return {i.width(), i.height()};
    }
    void drawObject(QPainter *p, const QRectF &r, QTextDocument *, int, const QTextFormat &f) override {
        const std::optional<int> n = figureOf(f);
        if (!n || *n < 0 || *n >= figures_.size()) return;
        if (const auto *img = std::get_if<QImage>(&figures_[*n])) {
            p->drawImage(r, *img);
            return;
        }
        const auto &scene = std::get<racechart::Scene>(figures_[*n]);
        p->save();
        p->translate(r.topLeft());
        p->scale(r.width() / scene.size.width(), r.height() / scene.size.height());
        racechart::paint(p, scene);
        p->restore();
    }

private:
    const QVector<Figure> figures_;
};

int pageAt(double y) { return int(std::floor(y / kBodyH)); }

bool isFigure(const QTextBlock &b) {
    constexpr double kSwatchH = 20;  // las muestras de una leyenda no cuentan
    for (auto it = b.begin(); !it.atEnd(); ++it) {
        const QTextCharFormat f = it.fragment().charFormat();
        if (figureOf(f) && f.toImageFormat().height() > kSwatchH) return true;
    }
    return false;
}

// lo que no debe separarse de un titulo: hasta su primera grafica y, si no tiene, el parrafo siguiente
QTextBlock keptWith(const QTextBlock &heading) {
    for (QTextBlock b = heading.next(); b.isValid() && b.blockFormat().headingLevel() == 0; b = b.next())
        if (isFigure(b)) return b;
    return heading.next();
}

// hasta donde llega: con la leyenda (una tabla) de una grafica, si la tiene
double bottomWith(const QAbstractTextDocumentLayout *l, const QTextBlock &b) {
    const QTextBlock after = b.next();
    QTextTable *legend = isFigure(b) && after.isValid() ? QTextCursor(after).currentTable() : nullptr;
    return (legend ? l->frameBoundingRect(legend) : l->blockBoundingRect(b)).bottom() - 1;
}

// una tabla con una foto: su texto va al lado y no se parte
bool hasFigure(const QTextFrame *f) {
    for (auto it = f->begin(); !it.atEnd(); ++it)
        if (isFigure(it.currentBlock())) return true;
    return false;
}

// si cabe en una pagina pero ha quedado entre dos, a la siguiente
bool needsBreak(double top, double bottom) {
    const bool atTop = top - pageAt(top) * kBodyH < 1;
    return !atTop && pageAt(top) != pageAt(bottom) && bottom - top <= kBodyH;
}

// ni un titulo al pie de una pagina con lo suyo en la siguiente, ni una foto separada de su texto
void keepTogether(QTextDocument &doc) {
    const QAbstractTextDocumentLayout *l = doc.documentLayout();
    for (auto it = doc.rootFrame()->begin(); !it.atEnd(); ++it) {
        if (QTextFrame *t = it.currentFrame()) {
            const QRectF r = l->frameBoundingRect(t);
            if (!hasFigure(t) || !needsBreak(r.top(), r.bottom() - 1)) continue;
            QTextFrameFormat f = t->frameFormat();
            f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            t->setFrameFormat(f);
            continue;
        }
        const QTextBlock b = it.currentBlock();
        if (b.blockFormat().headingLevel() == 0) continue;
        const QTextBlock end = keptWith(b);
        if (!end.isValid() || !needsBreak(l->blockBoundingRect(b).top(), bottomWith(l, end)))
            continue;
        QTextBlockFormat f = b.blockFormat();
        f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        QTextCursor(b).setBlockFormat(f);
    }
}

QFont textFont(int px) {
    QFont f(QStringLiteral("Segoe UI"));
    f.setStyleHint(QFont::SansSerif);
    f.setPixelSize(px);
    return f;
}
}  // namespace

QString figureTag(int n, QSizeF size) {
    return QStringLiteral("<img src=\"%1%2\" width=\"%3\" height=\"%4\">")
        .arg(kScheme).arg(n).arg(qRound(size.width())).arg(qRound(size.height()));
}

QByteArray pdf(const Document &d) {
    QTextDocument doc;
    doc.setUseDesignMetrics(true);  // sin esto, las letras se colocan para una pantalla y en papel quedan desiguales
    doc.setDocumentMargin(0);
    doc.setDefaultFont(textFont(12));
    doc.setDefaultStyleSheet(d.css);
    doc.documentLayout()->registerHandler(QTextFormat::ImageObject, new Figures(d.figures, &doc));
    doc.setHtml(d.body);
    doc.setPageSize(QSizeF(kWidth, kBodyH));
    keepTogether(doc);

    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    QPdfWriter w(&buf);
    w.setPageSize(QPageSize(QPageSize::A4));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));  // los margenes, aqui: el pie va en el de abajo
    w.setResolution(1200);
    w.setTitle(d.title);
    w.setCreator(QLatin1String(kAppName));
    QPainter p(&w);
    p.scale(w.resolution() / kDpi, w.resolution() / kDpi);
    // con su color, no el del tema de la app: en oscuro el texto es blanco, y aqui el papel tambien
    QAbstractTextDocumentLayout::PaintContext ink;
    ink.palette.setColor(QPalette::Text, QColor(0x1f, 0x23, 0x28));
    const int pages = doc.pageCount();
    for (int i = 0; i < pages; i++) {
        if (i > 0) w.newPage();
        p.save();
        p.translate(kMarginX, kMarginTop - i * kBodyH);
        ink.clip = QRectF(0, i * kBodyH, kWidth, kBodyH);
        p.setClipRect(ink.clip);
        doc.documentLayout()->draw(&p, ink);
        p.restore();
        p.setFont(textFont(10));
        p.setPen(QColor(0x63, 0x6c, 0x76));
        const QRectF foot(kMarginX, kPageH - 42, kWidth, 16);
        p.drawText(foot, Qt::AlignLeft | Qt::AlignVCenter, d.title);
        p.drawText(foot, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 / %2").arg(i + 1).arg(pages));
    }
    p.end();
    return out;
}

}  // namespace paper

#include "paper.moc"
