#pragma once
#include <QString>
#include <QVector>

#include "race_record.h"

// El informe de una o varias carreras, como pagina HTML de un solo fichero (las imagenes dentro, en base64): se abre en
// el navegador, se manda o se imprime a PDF. Arriba, cada carrera de un vistazo (de que hora a que hora, peor video,
// empeoramientos, cambios, sin problemas); debajo, un apartado plegable por piloto, los de mas problemas primero y
// abiertos, con cada empeoramiento de su video (de que hora a que hora, su peor momento y su imagen) y sus eventos;
// al final, la cronologia. Las horas, del reloj de este PC; al lado, el tiempo desde la salida.
// Sin widgets: lo pide el Historial (src/race_history.h); test/race_report_test.cpp lo prueba.
namespace racereport {

// race: el numero de la carrera (Race::no); 0, todas (la ultima primero)
QString html(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
             const QVector<racerec::Episode> &episodes, int race);

}  // namespace racereport
