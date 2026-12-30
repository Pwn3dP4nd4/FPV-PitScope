#pragma once
#include <QStyledItemDelegate>

// Pinta cada piloto de la lista de la ventana principal como una tarjeta: canal y SNR (de color) arriba, MHz y
// norma debajo y una barra con la SNR. Lo que dice cada una: pilotcard:: (src/pilot_card.h). El texto de la fila
// (Qt::DisplayRole) sigue siendo el de una linea, para copiar y para los lectores de pantalla.
class PilotDelegate : public QStyledItemDelegate {
public:
    // datos de la fila; Qt::UserRole son los MHz (los usa la ventana para ver el canal)
    // PinnedRole: un canal fijado (src/pinned_channels.h), no un piloto del escaneo: una franja del color de su tipo
    // (DigitalRole: HDZero) y una chincheta; sin barra, y la SNR solo si se esta viendo (SnrRole valido)
    enum Role { TitleRole = Qt::UserRole + 1, DetailRole, SnrRole, DigitalRole, PinnedRole, WatchingRole };

    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &index) const override;

private:
    void paintPinned(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index, const QRectF &card) const;
};
