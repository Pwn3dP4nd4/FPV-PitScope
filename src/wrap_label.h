#pragma once
#include <QLabel>

#include <algorithm>

// Un texto en una linea si hay sitio y en varias si no. Con setWordWrap solo, QLabel prefiere partirlo aunque
// sobre ancho; sin el, obliga a la pagina a ser tan ancha como el texto y en una ventana estrecha se corta.
class WrapLabel : public QLabel {
public:
    explicit WrapLabel(QWidget *parent = nullptr) : QLabel(parent) { setWordWrap(true); }
    QSize sizeHint() const override {
        ensurePolished();
        // +1: el ancho del texto puede tener decimales, y con uno de menos se partiria
        const int w = fontMetrics().size(0, text()).width() + 1 + 2 * margin();
        return {std::max(w, minimumSizeHint().width()), heightForWidth(w)};
    }
};
