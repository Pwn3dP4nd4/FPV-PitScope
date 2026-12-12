// Reparto de la zona del video entre varias imagenes (src/mosaic_layout.h): pantalla dividida con dos, mosaico con mas.
//   mosaic_layout_test        todos los casos; sale con 1 si alguno falla
#include <cstdio>
#include <string>

#include "mosaic_layout.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-70s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

constexpr double k4x3 = 4.0 / 3.0;

// dentro de la zona y sin pisarse
bool tidy(const QVector<QRect> &cells, QSize area) {
    for (int i = 0; i < cells.size(); ++i) {
        if (!QRect(QPoint(0, 0), area).contains(cells[i]) || cells[i].isEmpty()) return false;
        for (int j = i + 1; j < cells.size(); ++j)
            if (cells[i].intersects(cells[j])) return false;
    }
    return true;
}
}  // namespace

int main() {
    check(mosaic::cells(0, {800, 600}, k4x3, 4).isEmpty(), "sin imagenes, nada");
    const auto one = mosaic::cells(1, {800, 600}, k4x3, 4);
    check(one.size() == 1 && one[0] == QRect(0, 0, 800, 600), "una sola: toda la zona, como siempre");

    const auto wide = mosaic::cells(2, {1200, 500}, k4x3, 4);
    check(wide.size() == 2 && tidy(wide, {1200, 500}), "dos en una zona ancha: dentro y sin pisarse");
    check(wide.size() == 2 && wide[0].top() == wide[1].top() && wide[0].left() == 0 && wide[1].right() == 1199 &&
              wide[0].width() == wide[1].width(),
          "dos en una zona ancha: lado a lado, del mismo tamano");
    const auto tall = mosaic::cells(2, {400, 800}, k4x3, 4);
    check(tall.size() == 2 && tidy(tall, {400, 800}) && tall[0].left() == tall[1].left() &&
              tall[0].bottom() < tall[1].top(),
          "dos en una zona alta (movil): una encima de otra");

    // con un lado impar no se pierde el pixel: una sale 1 px mayor
    const auto odd = mosaic::cells(2, {360, 741}, k4x3, 4);
    check(odd.size() == 2 && odd[1].bottom() == 740 && qAbs(odd[0].height() - odd[1].height()) == 1,
          "dos con alto impar: hasta el ultimo pixel, 1 px de diferencia");

    const auto four = mosaic::cells(4, {1200, 900}, k4x3, 4);
    check(four.size() == 4 && tidy(four, {1200, 900}) && four[0].top() == four[1].top() &&
              four[2].top() == four[3].top() && four[0].top() < four[2].top(),
          "cuatro: 2x2");

    // tres a 16:9: 2x2 da imagenes mayores que tres en fila; la que queda sola, centrada
    const auto three = mosaic::cells(3, {1600, 900}, 16.0 / 9.0, 4);
    check(three.size() == 3 && tidy(three, {1600, 900}) && three[0].top() == three[1].top() &&
              three[2].top() > three[0].top(),
          "tres en 16:9: dos arriba y una abajo");
    check(three.size() == 3 && qAbs(three[2].center().x() - 800) <= 1, "tres: la de abajo, centrada");

    const auto many = mosaic::cells(7, {1280, 720}, k4x3, 4);
    check(many.size() == 7 && tidy(many, {1280, 720}), "siete: todas dentro y sin pisarse");
    // con la separacion entre ellas
    check(wide.size() == 2 && wide[1].left() - wide[0].right() - 1 == 4, "entre dos, la separacion pedida");

    std::printf(failures ? "\n%d FALLOS\n" : "\nOK\n", failures);
    return failures ? 1 : 0;
}
