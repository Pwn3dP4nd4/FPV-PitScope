#pragma once
#include <QHeaderView>
#include <QTreeView>

// Alto para ver rows filas de una linea y la cabecera. Las tablas del analizador van en una pagina que se desplaza:
// con la ventana baja todo queda en su minimo, y sin esto la de la carrera o el historial ensenaban 2-4 filas
inline void showRows(QTreeView *t, int rows) {
    constexpr int kRowPad = 6;  // lo que la fila suma al texto (los margenes del estilo), con holgura
    t->setMinimumHeight(t->header()->sizeHint().height() + rows * (t->fontMetrics().height() + kRowPad) +
                        2 * t->frameWidth());
}
