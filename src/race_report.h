#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

#include "race_record.h"

// El informe de una o varias carreras, como pagina HTML de un solo fichero (las imagenes dentro, en base64, salvo que
// ya esten guardadas al lado: imageSrc), que se abre en el navegador o se manda, o como PDF. Arriba, cada carrera de un
// vistazo (de que hora a que hora, peor video, empeoramientos, cambios, sin problemas) y todos sus pilotos juntos (la
// SNR de todos en una grafica y sus numeros en una tabla); debajo, un apartado plegable por piloto, los de mas problemas primero y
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

// Lo mismo en PDF (A4), con todos los apartados a la vista
QByteArray pdf(const QVector<racerec::Race> &races, const QVector<racerec::Event> &events,
               const QVector<racerec::Episode> &episodes, int race);

// El nombre (sin extension) con que se guarda sola una carrera al acabar (RaceHistory::raceEnded):
// "carrera-20261203-183012-1", cuando empezo y su numero (dos en el mismo segundo, al cambiar los fijados)
QString autosaveName(const racerec::Race &race);

// Los informes ya guardados, para abrirlos desde la app: los .html y .pdf de dir (la carpeta del autoguardado) y los de others
// (guardados a mano) que sigan ahi; sin repetir, del mas reciente al mas antiguo y como mucho max
QStringList savedReports(const QString &dir, const QStringList &others, int max);

}  // namespace racereport
