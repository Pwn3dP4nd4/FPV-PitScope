// Genera los iconos del programa a partir de assets/logo.svg (solo hace falta al cambiar el logo; los
// resultados van en el repo, el programa no necesita Qt SVG para ejecutarse).
//   make_icons assets/logo.svg assets/icons
// Escribe app-<N>.png (16..512), app.ico (16, 24, 32, 48, 64, 128, 256; entradas PNG, Windows Vista+) y
// app-maskable-512.png (la version web instalada en Android, web/manifest.webmanifest).
#include <QBuffer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QSvgRenderer>
#include <QtEndian>

#include <cstdio>

static QImage render(QSvgRenderer &svg, int n) {
    QImage img(n, n, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    svg.render(&p, QRectF(0, 0, n, n));
    return img;
}

// Icono "maskable": Android lo recorta con la forma del lanzador (circulo, gota...) y solo respeta el circulo del 80 %
// del centro. Uno normal (con su esquina redondeada y transparente) lo encoge sobre un fondo blanco. Aqui el fondo va
// a sangre y la pantalla del logo (el grupo "screen" de logo.svg) cabe en ese circulo (test/web_icon_test).
static QImage renderMaskable(QSvgRenderer &svg, int n) {
    QImage img(n, n, QImage::Format_ARGB32_Premultiplied);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient bg(0, 0, n, n);  // el degradado "bg" de logo.svg
    bg.setColorAt(0, QColor("#16233f"));
    bg.setColorAt(1, QColor("#0a1020"));
    p.fillRect(img.rect(), bg);
    const QRectF screen = svg.boundsOnElement(QStringLiteral("screen"));
    // medido: con 0.56 el borde del marco queda a un 35 % del centro (max. 40 %)
    const double k = 0.56 * n / screen.width();
    QRectF to(0, 0, screen.width() * k, screen.height() * k);
    to.moveCenter(QPointF(n / 2.0, n / 2.0));
    svg.render(&p, QStringLiteral("screen"), to);
    return img;
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (argc != 3) {
        std::fprintf(stderr, "uso: make_icons logo.svg dir_salida\n");
        return 2;
    }
    QSvgRenderer svg(QString::fromLocal8Bit(argv[1]));
    if (!svg.isValid()) {
        std::fprintf(stderr, "SVG no valido: %s\n", argv[1]);
        return 1;
    }
    const QString out = QString::fromLocal8Bit(argv[2]);
    for (int n : {16, 24, 32, 48, 64, 128, 256, 512})
        if (!render(svg, n).save(QStringLiteral("%1/app-%2.png").arg(out).arg(n))) return 1;
    if (!svg.elementExists(QStringLiteral("screen")) ||
        !renderMaskable(svg, 512).save(out + QStringLiteral("/app-maskable-512.png")))
        return 1;

    // ICO con imagenes PNG dentro
    const int sizes[] = {16, 24, 32, 48, 64, 128, 256};
    const int count = int(std::size(sizes));
    QList<QByteArray> pngs;
    for (int n : sizes) {
        QByteArray b;
        QBuffer buf(&b);
        buf.open(QIODevice::WriteOnly);
        render(svg, n).save(&buf, "PNG");
        pngs << b;
    }
    QByteArray ico;
    auto u16 = [&](quint16 v) { char c[2]; qToLittleEndian(v, c); ico.append(c, 2); };
    auto u32 = [&](quint32 v) { char c[4]; qToLittleEndian(v, c); ico.append(c, 4); };
    u16(0); u16(1); u16(quint16(count));
    quint32 off = 6 + 16 * count;
    for (int i = 0; i < count; i++) {
        ico.append(char(sizes[i] >= 256 ? 0 : sizes[i]));
        ico.append(char(sizes[i] >= 256 ? 0 : sizes[i]));
        ico.append(char(0)); ico.append(char(0));
        u16(1); u16(32);
        u32(quint32(pngs[i].size())); u32(off);
        off += quint32(pngs[i].size());
    }
    for (const auto &b : pngs) ico.append(b);
    QFile f(out + "/app.ico");
    if (!f.open(QIODevice::WriteOnly) || f.write(ico) != ico.size()) return 1;
    std::printf("OK: %s/app-*.png, app.ico, app-maskable-512.png\n", argv[2]);
    return 0;
}
