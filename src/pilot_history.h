#pragma once
// El historial de un piloto (src/pilot_log.h): su resumen, sus canales del mejor al peor y sus carreras, de la mas
// nueva a la mas vieja. Solo muestra; se abre desde la ventana de pilotos y mangas
#include <QDialog>

#include "pilot_log.h"

class PilotHistoryDialog : public QDialog {
    Q_OBJECT
   public:
    PilotHistoryDialog(const QString &name, const QVector<pilotlog::Entry> &mine, QWidget *parent = nullptr);

   private:
    QString summaryText(const pilotlog::Summary &s) const;
    QString channelsText(const pilotlog::Summary &s) const;
};
