#pragma once
#include <QString>
#include <QVector>

#include <functional>

#include "race_record.h"

// El informe de una o varias carreras, como pagina HTML de un solo fichero (las imagenes dentro, en base64, salvo que
// ya esten guardadas al lado: imageSrc): se abre en
// el navegador, se manda o se imprime a PDF. Arriba, cada carrera de un vistazo (de que hora a que hora, peor video,
// empeoramientos, cambios, sin problemas); debajo, un apartado plegable por piloto, los de mas problemas primero y
// abiertos, con cada empeoramiento de su video (de que hora a que hora, su peor momento y su imagen) y sus eventos;
// al final, la cronologia. Las horas, del reloj de este PC; al lado, el tiempo desde la salida.
// Sin widgets: lo pide el Historial (src/race_history.h); test/race_report_test.cpp lo prueba.
namespace racereport {

// Donde esta ya guardada la imagen de un evento Shot (ruta relativa al informe), para enlazarla en lugar de llevarla
// dentro: con los datos exportados al lado, que ya la guardan (RaceHistory::writeExport)
using ImageSrc = std::function<QString(const racerec::Event &)>;

// race: el numero de la carrera (Race::no); 0, todas (la ultima primero). imageSrc vacio: las imagenes, dentro
QString html(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
             const QVector<racerec::Episode> &episodes, int race, const ImageSrc &imageSrc = {});

}  // namespace racereport
