#pragma once
#include "screen_shape.h"

#include <QBoxLayout>
#include <QDialog>
#include <QLabel>
#include <QPixmap>
#include <QScrollArea>
#include <QScroller>

// Un aviso con icono, texto y botones (Acerca de, Compartir medicion), en lugar de un QMessageBox, que no sabe ocupar
// toda la pantalla. Monta en dialog el icono y el texto y lo coloca sobre parent (placeDialog: a pantalla completa en
// un movil). Devuelve la fila de los botones, que pone quien llama: en un movil en vertical, uno por linea y a todo lo
// ancho. El texto se desplaza y los botones quedan siempre a la vista: a pantalla completa no hay marco con que cerrar
inline QBoxLayout *layOutNotice(QDialog *dialog, const QWidget *parent, const QPixmap &icon, QLabel *text, QSize want) {
    const ScreenShape shape = parent ? screenShape(pageOf(parent)) : ScreenShape::Desktop;
    const bool portrait = shape == ScreenShape::Portrait;
    auto *picture = new QLabel;
    picture->setPixmap(icon);
    text->setWordWrap(true);
    // en vertical, el icono encima: al lado dejaba el texto en una columna estrecha
    auto *content = new QWidget;
    auto *row = new QBoxLayout(portrait ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, content);
    row->addWidget(picture, 0, Qt::AlignTop);
    row->addWidget(text, 1, Qt::AlignTop);
    if (portrait) row->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("noticeScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(content);
    QScroller::grabGesture(scroll->viewport(), QScroller::TouchGesture);
    auto *buttons = new QBoxLayout(portrait ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    if (shape == ScreenShape::Desktop) buttons->addStretch(1);  // a la derecha
    auto *v = new QVBoxLayout(dialog);
    v->addWidget(scroll, 1);
    v->addLayout(buttons);
    placeDialog(dialog, parent, want);
    return buttons;
}
