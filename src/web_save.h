#pragma once
#include <QByteArray>
#include <QString>

// Guardar desde la version web (Qt for WebAssembly): el informe de la carrera, sus datos, el espectro. Lo hace la
// pagina (window.pitscopeSave, web/index.html): en Android, el menu de compartir del sistema; si no, una descarga.
//   type: el tipo MIME ("text/html", "text/csv", "image/png"), para que el movil sepa con que abrirlo
void webSave(const QByteArray &bytes, const QString &name, const char *type);
